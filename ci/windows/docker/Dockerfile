FROM mcr.microsoft.com/windows/servercore:ltsc2022

SHELL ["powershell", "-Command", "$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue';"]
RUN echo . > 'C:\$RECYCLE.BIN';

RUN [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; \
    Invoke-WebRequest -UseBasicParsing -uri "https://github.com/msys2/msys2-installer/releases/download/2026-11-20/msys2-base-x86_64-20261120.sfx.exe" -OutFile msys2.exe; \
    .\msys2.exe -y -oC:\\; \
    Remove-Item msys2.exe; \
    Invoke-WebRequest -UseBasicParsing -uri "https://github.com/jrsoftware/issrc/releases/download/is-6_2_2/innosetup-6.2.2.exe" -OutFile innosetup-6.2.2.exe; \
    .\innosetup-6.2.2.exe /VERYSILENT /SP- /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /LOG=C:\iss.log /DIR=C:\innosetup;

RUN 'mkdir C:/msys64/home/docker/ && cd C:/msys64/home/docker/'

SHELL ["cmd", "/S", "/C"]
RUN setx PATH C:\msys64\bin;C:\msys64\mingw64\bin;C:\msys64\usr\bin;%PATH% & \
    setx HOME C:\msys64\home\docker & \
    setx CHERE_INVOKING yes & \
    setx MSYSTEM MINGW64

ENV CI_SCRIPT=ON

RUN C:\msys64\usr\bin\bash.exe -lc "pacman --noconfirm -Syyu" & \
   C:\msys64\usr\bin\bash.exe -lc "pacman --noconfirm -Sy msys2-keyring" & \
   C:\msys64\usr\bin\bash.exe -lc "pacman --noconfirm -Su" & \
   C:\msys64\usr\bin\bash.exe -lc "pacman --noconfirm -Syuu" & \
   C:\msys64\usr\bin\bash.exe -lc "pacman --noconfirm -Syuu"

WORKDIR C:\\msys64\\home\\docker

COPY mingw_toolchain.sh C:/msys64/home/docker/scripts/mingw_toolchain.sh
COPY windows_build_process.sh C:/msys64/home/docker/scripts/windows_build_process.sh
COPY build_and_create_installer.sh C:/msys64/home/docker/scripts/build_and_create_installer.sh
COPY sigrokdecode-windows-fix.patch C:/msys64/home/docker/scripts/sigrokdecode-windows-fix.patch
COPY versions.sh C:/msys64/home/docker/scripts/versions.sh

# A failed dependency build or tools download fails the image build: without "|| exit 1" the
# cleanup commands below still run and the last one sets the exit code.
# The packaging tools go straight to C:/msys64/home/docker/staging, where move_tools() in
# build_and_create_installer.sh picks them up, so CI does not download them on every job. The
# dependency sources stay in scripts/staging and are removed with scripts/ to keep the image small.
RUN C:\msys64\usr\bin\bash.exe -lc "C:/msys64/home/docker/scripts/windows_build_process.sh" && \
    C:\msys64\usr\bin\bash.exe -lc "STAGING_AREA=/home/docker/staging C:/msys64/home/docker/scripts/build_and_create_installer.sh download_tools" || exit 1 & \
    C:\msys64\usr\bin\bash.exe -lc "mv C:/msys64/home/docker/scripts/build-status C:/msys64/home/docker/build-status" & \
    C:\msys64\usr\bin\bash.exe -lc "pacman --noconfirm -Scc " & \
    rmdir /s /q C:\msys64\home\docker\scripts
