@echo off
set GIT=C:\Users\MehtaAkshaykumarRaje\Projii\.tools\mingit\cmd\git.exe
cd /d C:\Users\MehtaAkshaykumarRaje\Projii\snake-web
"%GIT%" add -A
"%GIT%" commit -m "Test CI/CD auto-deploy" > push.log 2>&1
"%GIT%" push origin main >> push.log 2>&1
echo EXIT=%ERRORLEVEL%>> push.log
