!IFNDEF OUT_DIR
OUT_DIR=build
!ENDIF

TARGET=$(OUT_DIR)\ruawds.exe
SRC=src\main.cpp
CXX=cl
CXXFLAGS=/nologo /std:c++17 /W4 /EHsc /permissive- /DUNICODE /D_UNICODE /utf-8
LDFLAGS=/link /nologo setupapi.lib cfgmgr32.lib advapi32.lib ole32.lib uuid.lib

all:
	if not exist "$(OUT_DIR)" mkdir "$(OUT_DIR)"
	$(CXX) $(CXXFLAGS) /Fo$(OUT_DIR)\ /Fe$(TARGET) $(SRC) $(LDFLAGS)

clean:
	if exist "$(OUT_DIR)" rmdir /s /q "$(OUT_DIR)"

help:
	@echo Usage:
	@echo   nmake /f Makefile
	@echo   nmake /f Makefile clean
