# Версия прошивки → макрос FW_VERSION (только для исходников проекта).
# Берётся из переменной окружения FW_VERSION (CI задаёт её из тега релиза),
# иначе из `git describe --tags --always --dirty`, иначе "dev".
import os
import subprocess

Import("env", "projenv")


def git_version():
    try:
        return subprocess.check_output(
            ["git", "describe", "--tags", "--always", "--dirty"],
            cwd=env.subst("$PROJECT_DIR"),
            stderr=subprocess.DEVNULL,
        ).decode().strip()
    except Exception:
        return "dev"


version = os.environ.get("FW_VERSION") or git_version()
projenv.Append(CPPDEFINES=[("FW_VERSION", env.StringifyMacro(version))])
print("FW_VERSION: %s" % version)
