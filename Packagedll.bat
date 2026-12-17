"C:\Program Files\MRE SDK V3.0.00\tools\DllPackage.exe" "D:\MyGitHub\t9-reader\t9-reader.vcproj"
if %errorlevel% == 0 (
 echo postbuild OK.
  copy t9-reader.vpp ..\..\..\MoDIS_VC9\WIN32FS\DRIVE_E\t9-reader.vpp /y
exit 0
)else (
echo postbuild error
  echo error code: %errorlevel%
  exit 1
)

