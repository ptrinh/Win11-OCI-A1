@echo off
setlocal
set "dir=C:\t\WindowsApps\PocketNT.GraphTest_1.0.0.0_arm64__kez3xf148gmdt"
if not exist "%dir%" mkdir "%dir%"
copy /b /y C:\t\appxgraph.exe "%dir%\appxgraph.exe" >nul
copy /b /y C:\t\appxgraph_dll.dll "%dir%\appxgraph_dll.dll" >nul
> "%dir%\AppxManifest.xml" (
  echo ^<?xml version="1.0" encoding="utf-8"?^>
  echo ^<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"^>
  echo   ^<Identity Name="PocketNT.GraphTest" Publisher="CN=PocketNT Test" Version="1.0.0.0" ProcessorArchitecture="arm64" /^>
  echo   ^<Applications^>
  echo     ^<Application Id="App" Executable="appxgraph.exe" EntryPoint="Windows.FullTrustApplication" /^>
  echo   ^</Applications^>
  echo   ^<Extensions^>
  echo     ^<Extension Category="windows.activatableClass.inProcessServer"^>
  echo       ^<InProcessServer^>
  echo         ^<Path^>appxgraph_dll.dll^</Path^>
  echo         ^<ActivatableClass ActivatableClassId="PocketNT.Test.SampleClass" ThreadingModel="both" /^>
  echo       ^</InProcessServer^>
  echo     ^</Extension^>
  echo   ^</Extensions^>
  echo ^</Package^>
)
"%dir%\appxgraph.exe"
set "rc=%errorlevel%"
del "%dir%\AppxManifest.xml"
del "%dir%\appxgraph_dll.dll"
del "%dir%\appxgraph.exe"
rmdir "%dir%"
exit /b %rc%
