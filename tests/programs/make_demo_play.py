# make_demo_play.py play.cpp OUT: the copy of play.cpp that the `demo` test compiles.
import sys

source = open(sys.argv[1]).read()
start = "uint32_t Play::demo_actions()\n{\n"
if source.count(start) != 1:
    sys.exit("Play::demo_actions() not found")
extra = "    if (demo_index >= 0) machine_.random_index = uint8_t(demo_index);\n"
open(sys.argv[2], "w").write(source.replace(start, start + extra))
