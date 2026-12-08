# Windows 로컬 빌드

필수 도구: Visual Studio 2022 C++ 데스크톱 도구, CMake, Git, uv,
WiX 5.0.2 및 UI/Util/Firewall 확장.
Qt는 현재 CI와 같은 6.11.3 MSVC x64 사용.

저장소 루트의 PowerShell에서 실행:

```powershell
uv tool install 'git+https://github.com/miurahr/aqtinstall.git@16db45a70b5905ad596941b223469bc86a56901e'
$env:AQT_CONFIG = "$PWD/.github/actions/install-dependencies/aqt.ini"
aqt install-qt windows desktop 6.11.3 win64_msvc2022_64 --outputdir deps/Qt
dotnet tool install --global wix --version 5.0.2
wix extension add --global WixToolset.UI.wixext/5.0.2 WixToolset.Util.wixext/5.0.2 WixToolset.Firewall.wixext/5.0.2

./tools/build-windows.ps1 -Action Build
./tools/build-windows.ps1 -Action Test
./tools/build-windows.ps1 -Action Package
```

출력 위치: `build/windows-release`. OpenSSL은 저장소에 고정된 vcpkg
baseline으로 설치. `-QtRoot`로 별도 Qt SDK 경로 지정 가능.

`Test`는 실제 Windows 클립보드를 비우는 `MSWindowsClipboardTests`를
기본 제외. 해당 테스트까지 실행하려면 `-IncludeClipboardTests` 지정.
빌드 및 테스트는 기존 설치와 서비스를 교체하지 않음.

MSI 교체 전 사용자 설정(`%APPDATA%/Deskflow`), 서버 구성 및 TLS 인증서
(`%ProgramData%/Deskflow`), 기존 설치 파일 백업 필요.
설치 교체에는 관리자 권한이 필요하며 서비스 재시작 중 입력 공유 일시 중단.
빌드·단위 테스트와 두 PC 간 한글 입력 및 화면 전환 실기 검증은 별도.

## 로컬 빌드 유지 및 winget 업데이트 차단

공식 패키지 업데이트로 포크의 잠금 전파·입력 패치가 교체되지 않도록
현재 Windows 사용자에서 Deskflow에 `Blocking` pin 적용.

```powershell
winget pin add --id Deskflow.Deskflow --exact --source winget --blocking --disable-interactivity
winget pin list --id Deskflow.Deskflow --exact --source winget --disable-interactivity
```

`Blocking` 확인 후 일반 `winget upgrade --all`과 Deskflow 개별 업그레이드 차단.
`--force`, pin 제거, winget 외부의 직접 설치는 예외.
다른 Windows 계정에서 winget을 실행하는 경우 해당 계정의 pin도 별도 확인.
참조: [Microsoft winget pin 문서](https://learn.microsoft.com/en-us/windows/package-manager/winget/pinning).

관리자 PowerShell 7에서 설치 스크립트 실행 예:

```powershell
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
./tools/install-windows.ps1 `
  -MsiPath ./build/windows-release/deskflow-1.27.0.9999-win-x64.msi `
  -BackupDirectory "$env:LOCALAPPDATA/DeskflowForkBackup/$stamp" `
  -ResultPath "./build/windows-release/install-$stamp/result.json"
```

GUI 종료·서비스 정지 전 설치 파일, 사용자 설정, 서비스 구성 및 TLS 파일 백업.
MSI 설치 후 GUI/core/daemon의 SHA-256 및 TLS 파일 보존 확인.
서비스 재시작 시 이전 core의 종료 코드 `0`과 새 core 실행 확인.
설치 스크립트 완료 후 `C:/Program Files/Deskflow/deskflow.exe` 실행하고
화면별 설정 및 클라이언트 재접속 확인. 입력 공유 중단이 포함된 절차.

GUI 종료 중 설치 스크립트가 중단되면 Deskflow GUI를 먼저 종료한 뒤
다시 실행한다. 이전 MSI로 복귀할 때는 화면 설정이 `screen_<name>` 또는
`computer_<name>` 그룹 중 어느 형식을 사용하는지 확인한다.
