@echo off
set PATH=C:\Users\MehtaAkshaykumarRaje\Projii\.tools\gh\bin;C:\Users\MehtaAkshaykumarRaje\Projii\.tools\mingit\cmd;%PATH%
cd /d C:\Users\MehtaAkshaykumarRaje\Projii\snake-web
gh repo create snake-game --public --source . --remote origin --push > repo.log 2>&1
echo EXIT=%ERRORLEVEL%>> repo.log
