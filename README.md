# GetDirSize64 NSIS plugin

GetDirSize64 NSIS Plugin: https://github.com/daveb49/getdirsize64  

This plugin provides a 64-bit directory folder or treesize for checking space on disk during installs.  
This is a partial replacement for the 32-bit plugin [Locate](https://nsis.sourceforge.io/Locate), which has no 64-bit version and also uses a slower method internally.

Use with NSIS 64-bit project: https://github.com/negrutiu/nsis  
or use the DateFix fork: https://github.com/daveb49/nsis64

Stats for negrutiu/nsis:  
[![License: zlib/libpng](https://img.shields.io/badge/License-zlib%2Flibpng-blue.svg)](http://nsis.sourceforge.net/License)
[![Latest Release](https://img.shields.io/badge/dynamic/json.svg?label=Latest%20Release&url=https%3A%2F%2Fapi.github.com%2Frepos%2Fnegrutiu%2Fnsis%2Freleases%2Flatest&query=%24.name&colorB=orange)](../../releases/latest)
[![Downloads](https://img.shields.io/github/downloads/negrutiu/nsis/total.svg?label=Downloads&colorB=orange)](../../releases/latest)
[![Static Badge](https://img.shields.io/badge/GitHub%20Marketplace-negrutiu%2Fnsis--install-blue?style=flat-square&logo=github)
](https://github.com/marketplace/actions/install-nsis-compiler)


### GetDirSize64 Features:
- Plugin provides these entry points:
  * `getdirsize64::GetDirSize64` - Get size of folder in bytes using Windows DIR cmd internally
  * `getdirsize64::GetDirTreeSize64` - Get size of whole subtree including and under specified folder using DIR /s
  * `getdirsize64::GetMBDirSize64` - Get size of folder in MB (divides by 1048576 = 2^20, rounding)
  * `getdirsize64::GetMBDirTreeSize64` - Get size of whole subtree in MB
- Internally uses Windows DIR cmd, noticeably faster than du utility or FindFile loops
- For use with `amd64` NSIS compilers (but could easily be built for 32-bit use if needed)
- Trims leading/trailing spaces from the path.
- Ensures paths with trailing backslashes or spaces work fine (quotes them in the DIR command).
- Returns 0 if the folder is empty or the DIR output is missing.
- Silently handles invalid folders without crashing.
- Works in non-English locales

### Usage:

- push full-path-to-folder
- getdirsize64::GetDirSize64 (or other entry point)
- pop to get Size requested

### EXAMPLE: GetDirSizeExample.nsi:

    Name "GetDirSize Example"
    OutFile "GetDirSizeExample.exe"
    RequestExecutionLevel user
    ShowInstDetails show
    InstProgressFlags smooth

    Section "CalculateSizes"

    ; Directory to measure
    StrCpy $5 "C:\Some\Path\Of\Interest"

    DetailPrint "Running GetDirSizeExample2 of [$5]"

    ; ---- Directory size ----
    DetailPrint "Calculating directory size..."
    Push "$5"
    getdirsize64::GetMBDirSize64
    Pop $0
    DetailPrint "Directory size: $0 MB"

    ; ---- Full tree size ----
    DetailPrint "Calculating full tree size..."
    Push "$5"
    getdirsize64::GetMBDirTreeSize64
    Pop $1
    DetailPrint "Full tree size: $1 MB"

    DetailPrint "Path: $5"
    DetailPrint "Finished GetDirSizeExample2"

    ; Final results
    MessageBox MB_OK "Done: folder=$0 MB, treesize=$1 MB"

    SectionEnd
