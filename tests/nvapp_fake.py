"""Standalone SDL process fixture. No access to the installed NVIDIA App."""
import ctypes
import os
import sys

if sys.argv[1] != "status" or int(sys.argv[2]) != os.getppid():
    sys.exit(3)
if ctypes.windll.kernel32.GetConsoleWindow():
    sys.exit(4)
sys.exit(10006)
