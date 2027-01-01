@echo off
rem fabrique.cmd : glisser l'image du disque (.iso) sur ce fichier, ou : fabrique.cmd "jeu.iso"
rem Lance fabrique.sh dans le Linux de Windows (WSL). Le VPK arrive a cote de ce fichier : sm2vita.vpk
setlocal
chcp 65001 > nul
title Spider-Man 2 pour PS Vita
if "%~1"=="" goto usage
if not exist "%~f1" goto absent
set "SM2_ISO=%~f1"
rem WSLENV, /p : Windows donne la variable a Linux, avec le chemin traduit (C:\... en /mnt/c/...)
set "WSLENV=SM2_ISO/p"
pushd "%~dp0"
where wsl > nul 2> nul
if errorlevel 1 goto wsl
echo Recherche du Linux de Windows (une minute au plus)...
set "D="
wsl -d Ubuntu -e true < nul > nul 2> nul
if not errorlevel 1 set "D=-d Ubuntu"
wsl %D% -e true < nul > nul 2> nul
if errorlevel 1 goto wsl
wsl %D% -u root -e sh ps2/port/recette/windows.sh outils
if errorlevel 1 goto echec
wsl %D% -e sh ps2/port/recette/windows.sh fabrique
if errorlevel 1 goto echec
echo.
echo C'est fait. Le fichier a installer sur la Vita :
echo   "%~dp0sm2vita.vpk"
goto fin

:usage
echo Glisse l'image de ton disque de Spider-Man 2 (version europeenne, fichier .iso) sur fabrique.cmd.
goto fin
:absent
echo Fichier introuvable : "%~f1"
goto fin
:wsl
echo Il faut d'abord installer le Linux de Windows (une seule fois) :
echo   1. Clic droit sur le menu Demarrer, puis Terminal (administrateur) ou PowerShell (administrateur).
echo   2. Taper :  wsl --install -d Ubuntu
echo   3. Redemarrer, ouvrir Ubuntu une fois et choisir un nom et un mot de passe.
echo   4. Glisser de nouveau le .iso sur fabrique.cmd.
goto fin
:echec
echo.
echo La fabrication s'est arretee. Relancer reprend ou elle en etait.
:fin
echo.
pause
