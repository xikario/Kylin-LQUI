"""Single-owner pipeline queue. Recompute decisions, never replay commands."""
import os

import native_worker
import ocr_budget


def fallback(state):
    mode = state["mode"]
    queue = {
        "full": ["manifest", "text"],
        "text": ["text"],
        "manifest": ["manifest"],
        "retry": ["retry"],
        "ocr": [],
    }[mode]
    if mode == "ocr" or (mode in ("text", "full") and state["ocr"]):
        if state["cloud"]:
            queue.append("cloud-ocr")
        queue.append("ocr")
    completed = state["completed"]
    pending = queue[len(completed) :]
    if completed != queue[: len(completed)] or (
        state["active"] and pending[:1] != [state["active"]]
    ):
        raise RuntimeError("建库任务顺序异常")
    floor = 256 if state["active"] else 384
    free = state["available"] if state["available"] is not None else 2 ** 63
    action = (
        "cancel"
        if state["cancel"]
        else "done"
        if not pending
        else "pressure"
        if free < floor
        else "wait"
        if state["active"]
        else "start"
    )
    memory = max(512, min(8192, state["memory"]))
    threads = max(1, min(4, state["threads"], state["cpus"], memory // 256, (free - 256) // 256))
    return dict(action=action, pending=pending, memory=memory, threads=threads, floor=floor)


class StageQueue:
    def __init__(self, args):
        mode = (
            "retry"
            if args.retry_documents_json
            else "manifest"
            if args.manifest_only
            else "text"
            if args.text_only
            else "ocr"
            if args.ocr_only
            else "full"
        )
        try:
            threads = int(os.environ.get("AI_SPACE_RUST_THREADS", "2"))
        except ValueError:
            threads = 2
        try:
            cpus = len(os.sched_getaffinity(0))
        except (AttributeError, OSError):
            cpus = os.cpu_count() or 1
        self.state = dict(
            mode=mode,
            ocr=args.ocr,
            cloud=bool(args.cloud_ocr_config),
            threads=max(1, min(4, threads)),
            memory=max(0, args.ocr_memory),
            cpus=cpus,
            completed=[],
            active=None,
            cancel=False,
        )
        self.backend = None

    def cancel(self, *_):
        # A signal may interrupt IPC. Never acquire the worker lock here.
        self.state["cancel"] = True

    def poll(self):
        available = ocr_budget.available_memory()
        self.state["available"] = None if available is None else max(0, available // (1024 ** 2))
        result = None
        if self.backend != "python":
            result = native_worker.request("schedule", self.state, timeout=0.75)
        if result is None:
            self.backend = "python"
            result = fallback(self.state)
        else:
            self.backend = "rust"
        if self.state["cancel"] or result["action"] == "cancel":
            raise InterruptedError("任务已暂停，已提交进度保留，当前未提交批次可能需要重新处理")
        if result["action"] == "pressure":
            raise ocr_budget.ResourcePressureError(
                "系统可用内存约 %d MiB，建库需要至少保留 %d MiB，任务已暂停，已提交进度保留"
                % (self.state["available"], result["floor"])
            )
        return result

    def next_stage(self):
        result = self.poll()
        if result["action"] == "done":
            return None
        if result["action"] != "start":
            raise RuntimeError("上一个建库阶段尚未结束")
        return result["pending"][0]

    def start(self, stage):
        result = self.poll()
        if result["action"] != "start" or result["pending"][0] != stage:
            raise RuntimeError("建库阶段顺序异常")
        self.state["active"] = stage
        return result

    def finish(self, stage):
        if self.state["active"] != stage:
            raise RuntimeError("建库阶段尚未启动")
        self.state["completed"].append(stage)
        self.state["active"] = None
