"""Collect the unmodified notices and license texts from the Qt source kits."""

import hashlib
import re
import sys
import tarfile
from pathlib import Path, PurePosixPath
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


VERSION = "6.12.1"
MODULES = ("qtbase", "qtsvg", "qtmultimedia", "qtwayland", "qtdeclarative")
LICENSE_NAME = re.compile(r"(?:^|[._-])(licen[cs]e|copying|copyright|notice|authors)(?:$|[._-])", re.I)


def add_file(bundle, name, contents):
    item = ZipInfo(name)
    item.compress_type = ZIP_DEFLATED
    bundle.writestr(item, contents)


def main(source, output):
    entries = []
    with ZipFile(output, "w") as bundle:
        for module in MODULES:
            archive = source / f"{module}-everywhere-src-{VERSION}.tar.xz"
            with archive.open("rb") as input_file:
                digest = hashlib.file_digest(input_file, "sha256").hexdigest()
            entries.append(f"{digest}  {archive.name}")
            with tarfile.open(archive) as files:
                for entry in files:
                    path = PurePosixPath(entry.name)
                    parts = path.parts[1:]
                    if not entry.isfile() or not parts or ".." in parts or path.is_absolute():
                        continue
                    main_license = len(parts) == 1 and LICENSE_NAME.search(path.name)
                    library_notice = parts[0] == "src" and (
                        path.name == "qt_attribution.json" or LICENSE_NAME.search(path.name)
                    )
                    if parts[0] == "LICENSES" or main_license or library_notice:
                        name = str(PurePosixPath(module, *parts))
                        with files.extractfile(entry) as notice:
                            add_file(bundle, name, notice.read())
        add_file(bundle, "SOURCE-ARCHIVES.sha256", ("\n".join(entries) + "\n").encode())


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
