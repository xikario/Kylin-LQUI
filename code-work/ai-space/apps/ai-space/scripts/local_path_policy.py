"""Canonical local-file boundaries shared by inventory and extraction."""
import os


def canonical(path):
    return os.path.realpath(os.path.abspath(os.path.expanduser(str(path))))


def _norm(path):
    return os.path.normpath(os.path.abspath(os.path.expanduser(str(path))))


def fast_norm(path):
    s = str(path)
    if (
        s
        and s[0] == os.sep
        and (len(s) == 1 or s[-1] != os.sep)
        and "//" not in s
        and "/./" not in s
        and "/../" not in s
        and not s.endswith(("/.", "/.."))
    ):
        return s
    return _norm(s)


class PathBoundaries:
    """Precompiled symlink-aware boundary matcher for hot loops."""

    def __init__(self, folders, roots=()):
        aliases = []
        for root in roots or ():
            if not root:
                continue
            norm_root = _norm(root)
            canon_root = canonical(root)
            if norm_root and canon_root and canon_root != norm_root:
                canon_prefix = os.sep if canon_root == os.sep else canon_root + os.sep
                aliases.append((canon_root, canon_prefix, norm_root))

        exact = set()
        prefixes = set()

        def add_boundary(clean):
            if not clean:
                return
            exact.add(clean)
            prefixes.add(os.sep if clean == os.sep else clean + os.sep)

        for folder in folders or ():
            if not folder:
                continue
            norm_folder = _norm(folder)
            canon_folder = canonical(folder)
            add_boundary(norm_folder)
            add_boundary(canon_folder)
            canon_folder_prefix = os.sep if canon_folder == os.sep else canon_folder + os.sep
            for canon_root, canon_prefix, norm_root in aliases:
                if canon_folder == canon_root or canon_folder.startswith(canon_prefix):
                    if canon_root == os.sep:
                        rel = canon_folder[1:]
                    else:
                        rel = canon_folder[
                            len(canon_root) + (1 if len(canon_folder) > len(canon_root) else 0) :
                        ]
                    if not rel:
                        mapped = norm_root
                    elif norm_root == os.sep:
                        mapped = os.sep + rel
                    else:
                        mapped = norm_root + os.sep + rel
                    add_boundary(_norm(mapped))
                elif canon_root == canon_folder or canon_root.startswith(canon_folder_prefix):
                    add_boundary(norm_root)

        self._exact = frozenset(exact)
        self._prefixes = tuple(sorted(prefixes))

    def __bool__(self):
        return bool(self._exact)

    def matches_normalized(self, norm_path: str) -> bool:
        if not self._exact or not norm_path:
            return False
        return norm_path in self._exact or norm_path.startswith(self._prefixes)

    def matches(self, path) -> bool:
        if not self._exact or not path:
            return False
        return self.matches_normalized(fast_norm(path))


def inside(path, folder):
    child, parent = canonical(path), canonical(folder)
    return child == parent or child.startswith(parent.rstrip(os.sep) + os.sep)


def excluded(path, folders):
    return any(inside(path, folder) for folder in folders)


def local_read_allowed(path, roots, excludes):
    return (
        os.path.isabs(path)
        and not excluded(path, excludes)
        and any(inside(path, root) for root in roots)
    )
