"""Explicit legacy audit order; plain and protected validation stay strict by default."""
from pathlib import Path
from tempfile import TemporaryDirectory
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/lzpack"))
import lzpack
from runtime_layout import Archive

with TemporaryDirectory() as name:
    root = Path(name)
    first, last = root / "first", root / "last"
    first.write_bytes(b"first legacy texture")
    last.write_bytes(b"last registered texture")
    raw = root / "legacy.db0"
    lzpack.make_db([("textures\\sample.dds", first), ("Textures\\SAMPLE.dds", last)], raw, "$game_data$\\")
    try:
        Archive(raw, None, "client")
    except ValueError as exc:
        assert "Duplicate" in str(exc)
    else:
        raise AssertionError("Default release validation accepted duplicate paths")
    archive = Archive(raw, None, "client", allow_legacy_duplicates=True)
    assert archive.legacy_duplicates == ["gamedata\\textures\\sample.dds"]
    archive.extract("gamedata\\textures\\sample.dds", root / "extracted")
    assert (root / "extracted").read_bytes() == last.read_bytes()
    key = bytes(range(32))  # synthetic fixture key; no production key material
    protected = root / "protected.db0"
    lzpack.protect(raw, protected, key)
    try:
        Archive(protected, key, "client")
    except ValueError as exc:
        assert "Duplicate" in str(exc)
    else:
        raise AssertionError("Protected release validation accepted duplicate paths by default")
    wrapped = Archive(protected, key, "client", allow_legacy_duplicates=True)
    wrapped.extract("gamedata\\textures\\sample.dds", root / "wrapped-extracted")
    assert (root / "wrapped-extracted").read_bytes() == last.read_bytes()
print("PASS explicit legacy registration order, wrapped base archives and strict default validation")
