# -*- mode: python ; coding: utf-8 -*-

a = Analysis(
    ['app.py'],
    hiddenimports=['_ruamel_yaml'],
)
pyz = PYZ(a.pure)
exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.datas,
    [],
    name='AntConfigEditor',
    console=False,
    upx=False,
)
