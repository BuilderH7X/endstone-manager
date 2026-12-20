from pathlib import Path
import sys

source = Path(sys.argv[1])
scripts = Path(__file__).resolve().parent
path = source / "tests" / "Phase20Stage3Updates.cpp"
text = path.read_text()
text = '#include "' + str(scripts / "updater-network.inc").replace("\\", "/") + '"\n' + text
marker = "int runPhase20Stage3Updates(const QStringList &arguments)\n{\n"
assert text.count(marker) == 1
path.write_text(text.replace(marker, marker + (scripts / "updater-driver.inc").read_text()))
