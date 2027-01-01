@ECHO OFF
REM  Copyright (C) 2026-2027 Kamila Szewczyk
REM
REM  This program is free software; you can redistribute it and/or modify
REM  it under the terms of the GNU General Public License as published by
REM  the Free Software Foundation, version 3.
REM
REM  This program is distributed in the hope that it will be useful,
REM  but WITHOUT ANY WARRANTY; without even the implied warranty of
REM  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
REM  GNU General Public License for more details.
REM
REM  You should have received a copy of the GNU General Public License
REM  along with this program. If not, see <http://www.gnu.org/licenses/>.
C:
SET PATH=C:\BIN;C:\BLD
SET PATH_SEPARATOR=:
SET TMPDIR=C:\TMP
SET TEMP=C:\TMP
SET GO32TMP=C:\TMP
SET BLR=C:\BLD\BALROGG.EXE
SET BLR_TEST_DATA=C:\SRC\DATA
SET BLR_TEST_REGRESS=C:\SRC\REGRESS
SET BLR_TEST_LEVEL=@LEVEL@
CD C:\TMP
C:\BLD\TSUITE.EXE --report=COM1 @ARGS@
IF ERRORLEVEL 1 GOTO FAILED
ECHO 0>C:\STATUS.TXT
GOTO FINISH
:FAILED
ECHO 1>C:\STATUS.TXT
:FINISH
C:\BIN\SYNC.EXE
C:\BIN\EXIT.EXE
