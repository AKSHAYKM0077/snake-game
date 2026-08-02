@echo off
cd /d C:\Users\MehtaAkshaykumarRaje\Projii\snake-web
call "%APPDATA%\npm\vercel.cmd" git connect https://github.com/AKSHAYKM0077/snake-game --yes --scope ksof > connect.log 2>&1
echo EXIT=%ERRORLEVEL%>> connect.log
