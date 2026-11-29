import os
import sys

SRC = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "src", "wordclock")
if SRC not in sys.path:
    sys.path.insert(0, SRC)
