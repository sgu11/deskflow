# Windows 서버 세션 잠금 전파

기존 macOS 포크의 `PrimaryScreenSaverActivated` → `Server::onScreensaver()` →
`CSEC` 경로를 Windows 서버에도 연결. 프로토콜 변경 없음.

- 서버의 화면 감시 활성화 중 core 이벤트 스레드에서 250ms 간격으로 WTS 조회.
- core 프로세스가 속한 세션의 `WTSSessionInfoEx.SessionFlags`로 실제 잠금 판별.
- 최초 조회부터 잠긴 상태이면 활성화 전송. 같은 상태의 반복 전송 방지.
- 조회 실패·알 수 없는 상태는 기존 상태 유지. UAC 보안 데스크톱과 화면 보호기만
  실행한 경우는 잠금으로 취급하지 않음.
- 잠금 중 클라이언트 재접속에는 기존 서버의 활성 상태 재전송 코드 사용.
- 서버 잠금 해제 시 `CSEC off` 전송. 클라이언트의 잠금 해제 인증은 각 장치에서 수행.
- 이벤트 루프 지연·절전·연결 단절 중 즉시 전파는 보장하지 않음.

WTS 판별 기준: [Microsoft WTSINFOEX_LEVEL1_W 문서](https://learn.microsoft.com/en-us/windows/win32/api/wtsapi32/ns-wtsapi32-wtsinfoex_level1_w).
대상은 현재 Deskflow 지원 Windows 환경. Windows 7/Server 2008 R2의 반전된 플래그는 미지원.

## 클라이언트 조건

[macOS 잠금 전파](macos-lock-sync.md)와 동일한 Waynergy `screensaver/start`
잠금 훅 사용. `screensaver/stop`은 빈 동작으로 설정.
일반 Deskflow 클라이언트는 `Computer::screensaver()`가 no-op이므로 이 서버 변경만으로
OS 잠금이 실행되지 않음. 클라이언트별 잠금 처리 지원 필요.

## 빌드 및 검증

```powershell
./tools/build-windows.ps1 -Action Build
./tools/build-windows.ps1 -Action Test
./tools/build-windows.ps1 -Action Package
```

`MSWindowsSessionLockTests`에서 최초 잠금/비잠금, 중복 알림, 잠금 중 조회 실패,
조회 복구, 잠금 해제 및 재잠금 검증. 실제 OS 잠금이나 네트워크 전파 검증과는 별개.

설치본 교체는 [Windows 로컬 빌드](windows-local.md)의 백업·설치 절차 사용.
교체 및 서비스 재시작 중 입력 공유 일시 중단.

실기 검증 순서:

1. 새 서버 실행 후 잠금 훅이 설정된 Waynergy 클라이언트 연결.
2. Windows에서 `Win+L` 또는 시작 메뉴의 잠금 실행.
3. 서버 로그의 `Windows session locked; synchronizing clients`와 클라이언트의
   실제 인증 잠금 상태 확인.
4. Windows만 잠금 해제 후 클라이언트의 잠금 유지 확인.
5. 입력이 클라이언트에 있는 상태에서 Windows 잠금 반복.
6. 서버 잠금 중 클라이언트 재접속 및 서버 재시작 후 잠금 전파 확인.
7. 화면 보호기만 실행하거나 UAC 창을 띄웠을 때 오잠금이 없는지 확인.
