"""Exercise installed decoders, never mistake a silent fallback for native parity."""
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

runtime = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(runtime))
import native_worker as worker
import smart_space_extract as extract
import smart_space_indexer as indexer
import smart_space_knowledge as knowledge
import knowledge_library as library
import cloud_ocr_alibaba as cloud
import ocr_budget
import ocr_cache
import test_knowledge_library as limits
import test_legacy_ppt as ppt
import test_smart_space_extract as original
import test_cloud_ocr_alibaba as provider

# Exercise the real packaged CLI in all subprocesses, including the mock API tests.
provider.SCRIPTS = runtime
limits.SCRIPTS = runtime
ppt.SCRIPTS = runtime
assert Path(extract.__file__).parent == runtime
os.environ.update(
    AI_SPACE_BACKEND="rust",
    AI_SPACE_OCR_CPU_PERCENT="100",
    AI_SPACE_OCR_LANGUAGES="chi_sim+eng",
    AI_SPACE_RESERVE_GIB="0.01",
)
assert worker.request("capabilities") == 2


def compare(path):
    with patch.dict(os.environ, AI_SPACE_BACKEND="python"):
        reference = extract.Extraction(path)
        expected = list(reference)
    actual = extract.Extraction(path)
    got = list(actual)
    assert actual.backend == "rust", (path, actual.issues)
    assert (got, actual.issues, actual.status) == (expected, reference.issues, reference.status), (
        path,
        str(got)[:200],
        str(expected)[:200],
        actual.issues,
        reference.issues,
    )
    return got


def document_tests(root):
    for suffix, codec in [
        ("txt", "utf-8-sig"),
        ("md", "gb18030"),
        ("csv", "utf-16"),
        ("tsv", "utf-32"),
        ("html", "utf-8"),
        ("markdown", "utf-8"),
    ]:
        path = root / ("空 格." + suffix)
        path.write_bytes(("销售,数量\r\n终端,25\n\n<strong>部署</strong>\r更新").encode(codec))
        assert len(compare(path)) == 4
        for budget in (1, 12, 12000):
            with patch.dict(os.environ, AI_SPACE_BACKEND="python"):
                preview = indexer.extract_plain_text(path, budget)
            assert indexer.extract_plain_text(path, budget) == preview
    path = root / "large.log"
    path.write_text(("日志记录\n" * 65000) + "Error: 示例\n" + "后续\n" * 65000)
    assert any("Error:" in v for _, v in compare(path))
    path = root / "large.txt"
    path.write_text("终端🔍" * 90000)
    assert len(compare(path)) == 5
    with patch.dict(os.environ, AI_SPACE_MAX_DOCUMENT_CHARS="1024"):
        assert len(compare(path)[0][1]) == 1024
    path = root / "note.rtf"
    path.write_bytes(br"{\rtf1\ansi\ansicpg936 Example\par \u20013?\u25991? {\pict 9900}\tab End}")
    assert "中文" in compare(path)[0][1]
    path = root / "正文.odt"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("content.xml", "<doc><h>标题</h><p>A<span>你好</span>&amp;B&#33;</p></doc>")
    assert compare(path)[1][1] == "A你好&B!"
    path = root / "幻灯.dps"
    ppt.single_slide(path)
    assert compare(path)[0][1] == "中文正文\n下一段"
    path = root / "test.docx"
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(
            "word/document.xml",
            '<!DOCTYPE z [<!ENTITY xx "forbidden">]><doc><body><p><t>&xx;</t></p></body></doc>',
        )
    try:
        list(extract.Extraction(path))
        raise AssertionError("DTD accepted")
    except ValueError as exc:
        assert "xml_dtd_not_supported" in str(exc)
    with patch.object(
        extract.Extraction, "extract_docx", side_effect=AssertionError("docx fallback")
    ), patch.object(
        extract.Extraction, "extract_pptx", side_effect=AssertionError("pptx fallback")
    ), patch.object(
        extract.Extraction, "extract_xlsx", side_effect=AssertionError("xlsx fallback")
    ):
        suite = unittest.TestSuite(
            original.StructuredExtractionTest(name)
            for name in unittest.defaultTestLoader.getTestCaseNames(
                original.StructuredExtractionTest
            )
            if name.startswith(("test_docx", "test_pptx", "test_xlsx"))
        )
        assert suite.countTestCases() >= 4 and unittest.TextTestRunner().run(suite).wasSuccessful()
    word = bytearray(2048)
    for pos, value in [(32, 14), (62, 22), (152, 34)]:
        struct.pack_into("<H", word, pos, value)
    text = "主文档\r仅正文"
    struct.pack_into("<I", word, 76, len(text))
    plc = struct.pack("<IIHIH", 0, len(text), 0, 1024, 0)
    clx = b"\2" + struct.pack("<I", len(plc)) + plc
    struct.pack_into("<II", word, 154 + 33 * 8, 0, len(clx))
    word[1024 : 1024 + len(text) * 2] = text.encode("utf-16le")
    (root / "word").write_bytes(word)
    (root / "table").write_bytes(clx)
    records = list(
        worker.records(dict(kind="doc", path=str(root / "word"), other=str(root / "table")))
    )
    assert records[-1] == ["done"] and [r[2] for r in records if r[0] == "block"] == text.split(
        "\r"
    )
    assert worker.request("biff_row", dict(row=3, cells=[[27, "国产化"]], headers={"27": "名称"})) == [
        {"27": "名称"},
        "AA3 (名称): 国产化",
    ]
    print("PASS text encodings, log, truncation, RTF, ODF, DOC, PPT, BIFF labels, Office XML, DTD")


def interruption(root):
    path = root / "resume.txt"
    path.write_text("第一行\n第二行\n第三行")

    def interrupted(spec):
        yield ["blocks", "行 1\0第一行\0"]
        raise OSError("decoder exit")

    with patch.object(worker, "records", interrupted):
        assert list(extract.Extraction(path)) == [("行 1", "第一行"), ("行 2", "第二行"), ("行 3", "第三行")]
        path.write_text("changed")
        try:
            list(extract.Extraction(path))
            raise AssertionError("prefix mismatch accepted")
        except RuntimeError as e:
            assert "prefix" in str(e)
    print("PASS verified prefix recovery and changed-prefix rejection")


def cache_tests(root):
    folder = root / "cache"

    def page(n):
        return folder / ("%064x.txt" % n)

    with patch.object(
        ocr_cache, "PageCache", side_effect=AssertionError("cache fallback")
    ), patch.object(ocr_cache, "MAX_PAGES", 3):
        for index in range(5):
            ocr_cache.save(page(index), str(index) * 5, 10)
        assert (
            not page(2).exists()
            and worker.request("cache_read", dict(path=str(page(4)))) == "44444"
        )
        for index in range(5, 10):
            ocr_cache.save(page(index), "", 10)
        assert len(list(folder.glob("*.txt"))) == 3
        page(1).symlink_to(page(9))
        assert ocr_cache.read(page(1)) is None
        worker.close()
        (folder / ".page-12345678").write_bytes(b"stale")
        ocr_cache.save(page(99), "有效", 10)
        assert not (folder / ".page-12345678").exists()
        with sqlite3.connect(str(folder / ".pages.sqlite")) as db:
            assert db.execute("select total,entries from counters").fetchone() == (6, 3)
            assert db.execute("pragma integrity_check").fetchone() == ("ok",)
    with patch.dict(os.environ, AI_SPACE_BACKEND="python"):
        assert ocr_cache.read(page(99)) == "有效"
    assert cloud.file_content_sha256(page(99)) == hashlib.sha256("有效".encode()).hexdigest()
    print(
        "PASS atomic cache, pruning, empty pages, crash reconciliation, symlinks and legacy reads"
    )


def tools(root):
    with tempfile.TemporaryFile() as f:
        proc = ocr_budget.run_ocr(
            [
                sys.executable,
                "-c",
                'import os,sys; print(os.getenv("OMP_NUM_THREADS"));sys.stderr.write("X"*8000)',
            ],
            stdout=f,
            timeout=4,
        )
        f.seek(0)
        assert (
            proc.backend == "rust"
            and proc.returncode == 0
            and f.read() == b"1\n"
            and len(proc.stderr) == 4096
        )
    target = root / "layer"
    target.write_text("第一页\f\f第三页\f")
    assert list(worker.records(dict(kind="pdf-layer", path=str(target)))) == [
        ["page", 1, "第一页"],
        ["page", 2, ""],
        ["page", 3, "第三页"],
        ["done"],
    ]
    assert worker.request("quota", [100, 30, 80, 100]) == "reserve"
    assert worker.request("quota", [100, 51, 10, 50]) == "quota"
    assert worker.request(
        "fusion", [[True, 99, 1], [False, 80, 2], [False, 80, 1], [False, 80, 1]]
    ) == [2, 3, 1, 0]
    assert worker.request("cloud", dict(op="candidate", issues=["page_needs_ocr:4"])) == dict(
        skip=False, pages=[4]
    )
    assert not worker.request("cloud", dict(op="admit", limit=10, used=10))
    print("PASS tool supervisor, stderr limit, PDF pages, quota, fusion and cloud admission")


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    os.environ.update(HOME=temp, XDG_CONFIG_HOME=temp + "/config", XDG_DATA_HOME=temp + "/data")
    document_tests(root)
    interruption(root)
    cache_tests(root)
    suite = unittest.TestSuite(
        limits.KnowledgeLibraryTest(name)
        for name in (
            "test_real_ocr_child_limits_and_cpu_duty",
            "test_cancel_ocr_reaps_stopped_child",
            "test_low_memory_prevents_ocr_spawn",
            "test_ocr_cache_resume_version_and_bound",
        )
    )
    assert unittest.TextTestRunner().run(suite).wasSuccessful()
    tools(root)
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(provider.CloudOcrAlibabaTests)
    assert unittest.TextTestRunner().run(suite).wasSuccessful()
    assert worker.enabled()
    worker.close()
    print("PASS installed cloud adapter, local mock only")
