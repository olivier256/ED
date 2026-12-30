@echo off
rem Compile ED.EXE (Microsoft C 6.0) : voir MAKEFILE.
rem Les OBJ sont gardes dans OBJ ; seuls les fichiers modifies sont recompiles.
rem Pour tout recompiler : MAKE /a
nmk %1 ED.EXE
