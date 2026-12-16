@echo off
set "PROJ_DIR=%~dp0"
if "%PROJ_DIR:~-1%"=="\" set "PROJ_DIR=%PROJ_DIR:~0,-1%"
if not exist "%PROJ_DIR%\arm" mkdir "%PROJ_DIR%\arm"

REM Precheck the Resource
"C:\Program Files (x86)\MRE SDK V3.0.00\tools\ResEditor\CmdShell.exe" save "%PROJ_DIR%\Textvp_v2.vcproj"

REM Compile gccmain.c
"C:\Program Files (x86)\CodeSourcery\Sourcery_CodeBench_Lite_for_ARM_EABI\Bin\arm-none-eabi-gcc" -c -fpic -g -mcpu=arm7tdmi-s -fvisibility=hidden -mthumb -mlittle-endian -O2 -D__MRE_COMPILER_GCC__ -fno-exceptions -fno-non-call-exceptions -o "%PROJ_DIR%\arm\gccmain.o" -c "C:\Program Files (x86)\MRE SDK V3.0.00\lib\MRE30\src\gccmain.c" -D _MINIGUI_LIB_ -D _USE_MINIGUIENTRY -D _NOUNIX_ -D _FOR_WNC -D __MRE_SDK__ -D __MRE_VENUS_NORMAL__ -D __MMI_MAINLCD_240X320__ -I "C:\Program Files (x86)\MRE SDK V3.0.00\include" -I "C:\Program Files (x86)\MRE SDK V3.0.00\include\service" -I "%PROJ_DIR%\ResID" -I "%PROJ_DIR%"

REM Compile Textvp_v2.c
"C:\Program Files (x86)\CodeSourcery\Sourcery_CodeBench_Lite_for_ARM_EABI\Bin\arm-none-eabi-gcc" -c -fpic -g -mcpu=arm7tdmi-s -fvisibility=hidden -mthumb -mlittle-endian -O2 -D__MRE_COMPILER_GCC__ -fno-exceptions -fno-non-call-exceptions -o "%PROJ_DIR%\arm\Textvp_v2.o" -c "%PROJ_DIR%\Textvp_v2.c" -D _MINIGUI_LIB_ -D _USE_MINIGUIENTRY -D _NOUNIX_ -D _FOR_WNC -D __MRE_SDK__ -D __MRE_VENUS_NORMAL__ -D __MMI_MAINLCD_240X320__ -I "C:\Program Files (x86)\MRE SDK V3.0.00\include" -I "C:\Program Files (x86)\MRE SDK V3.0.00\include\service" -I "%PROJ_DIR%\ResID" -I "%PROJ_DIR%"

REM Link app
"C:\Program Files (x86)\CodeSourcery\Sourcery_CodeBench_Lite_for_ARM_EABI\Bin\arm-none-eabi-gcc" -o "%PROJ_DIR%\Textvp_v2.axf" "%PROJ_DIR%\arm\gccmain.o" "%PROJ_DIR%\arm\Textvp_v2.o" -fpic -msvr4-struct-return -pie -T "C:\Program Files (x86)\MRE SDK V3.0.00\lib\MRE30\armgcc\scat.ld" -l:"C:\Program Files (x86)\MRE SDK V3.0.00\lib\MRE30\armgcc\percommon.a" -l:"C:\Program Files (x86)\MRE SDK V3.0.00\lib\MRE30\armgcc\perfile.a" -l:"C:\Program Files (x86)\MRE SDK V3.0.00\lib\MRE30\armgcc\persysfile.a" -l:"C:\Program Files (x86)\MRE SDK V3.0.00\lib\MRE30\armgcc\persysstorage.a"

REM Pack resource to app
"C:\Program Files (x86)\MRE SDK V3.0.00\tools\ResEditor\CmdShell.exe" pack -silent -resolution 240x320 -o "%PROJ_DIR%\Textvp_v2.pkd" -e AXF "%PROJ_DIR%\Textvp_v2.vcproj" "%PROJ_DIR%\Textvp_v2.axf"

REM Add tag information and produce final .vxp
"C:\Program Files (x86)\MRE SDK V3.0.00\tools\PackDigist.exe" "%PROJ_DIR%\Textvp_v2.vcproj" "Textvp_v2B" "0.2.0" "RDZDX-Fork" "0" "NotSupportBg" "Not Support rotate" "Textvp_v2B" "Textvp_v2B" "Textvp_v2B" "9246012102087182" "content" " File SysFile SysStorage" "vxp" "GCC" "PKD" "UnCompress" "NoVPI" "Adaptable" "15728960" "UnSysMemAble" "    " "-1" "UNPUSH" "-1" "" "UnAutoStart" "UnTransferImg" "NoIdleShortcut" "%PROJ_DIR%\arm" "%PROJ_DIR%\build.log"
pause
