#!/usr/bin/env python3
"""Adds the files of your own copy of MotorStorm: Pacific Rift to the PS5 app. Runs on a PC with Python 3.8 or newer; nothing is downloaded and your copy is only read.

  python setup.py <PPSA30485 folder> <game> <RPCS3 folder>

<game>           your European disc, BCES00129 version 01.00: a decrypted .iso, or the folder that has PS3_GAME in it (what RPCS3 can start)
<RPCS3 folder>   an RPCS3 with the PS3 firmware installed: it decrypts the game's program (rpcs3 --decrypt), and the fonts, certificates and
                 music decoder the game loads from the firmware are copied from its dev_flash folder
                 Instead of it: --elf <EBOOT.elf> --flash <dev_flash folder>

When it's done, copy the whole PPSA30485 folder to /data/homebrew/ on the PS5. Your folder then holds the game's files: don't share it.
"""
import argparse, hashlib, os, re, shutil, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, 'lift')]
import disc, icon
T = 'PPSA30485'
ELF_SHA = 'bbb7fe2545e54847483439f59cda54e907db23a111d7afe9a1b655624886b287'
FLASH = ('data/cert', 'data/font'); PIC = 'sys/external/flashMP3.pic'

def wanted(name):
    """the path the game asks for on the PS5 (its file system tells upper from lower case), or None for files that aren't needed:
    some videos are on the disc once per region, and the European game plays its own"""
    n = name.lower()
    if n == '/ps3_game/param.sfo': return 'PS3_GAME/PARAM.SFO'
    m = re.fullmatch('/ps3_game/tropdir/([^/]+)/trophy.trp', n)
    if m: return 'PS3_GAME/TROPDIR/%s/TROPHY.TRP' % m.group(1).upper()
    if re.fullmatch(r'/ps3_game/usrdir/gui/video/gui/(gui_intro_(us|kor|jap|eu_sd)|intro|attract_(j|k|us))\.bik', n): return None
    if n == '/ps3_game/usrdir/ms2.psarc' or re.fullmatch(r'/ps3_game/usrdir/gui/(fonts|video)/.+', n): return 'PS3_GAME/USRDIR' + n[len('/ps3_game/usrdir'):]
    return None

def decrypt(boot, rpcs3, tmp):
    exe = next((os.path.join(rpcs3, x) for x in ('rpcs3.exe', 'rpcs3') if os.path.isfile(os.path.join(rpcs3, x))), None)
    if not exe: sys.exit('no rpcs3 program in ' + rpcs3)
    p = os.path.join(tmp, 'EBOOT.BIN'); open(p, 'wb').write(boot); subprocess.run([exe, '--decrypt', p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=300)
    e = os.path.join(tmp, 'EBOOT.elf')
    if not os.path.isfile(e): sys.exit('RPCS3 did not decrypt the program. Start RPCS3 once and check that the PS3 firmware is installed (File > Install Firmware).')
    return e

def firmware(flash, app):
    todo = [PIC]
    for d in FLASH: todo += [os.path.relpath(os.path.join(r, f), flash).replace(os.sep, '/') for r, _, fs in os.walk(os.path.join(flash, d)) for f in fs]
    if not os.path.isfile(os.path.join(flash, PIC)) or not all(any(x.startswith(d + '/') for x in todo) for d in FLASH): sys.exit('no PS3 firmware in %s: install it in RPCS3 first (File > Install Firmware)' % flash)
    if os.path.isfile(os.path.join(flash, 'sys/external/flashATRAC.pic')): todo.append('sys/external/flashATRAC.pic')     # the program names it as well
    for x in todo: to = app + '/dev_flash/' + x; os.makedirs(os.path.dirname(to), exist_ok=True); shutil.copyfile(os.path.join(flash, x), to)
    print('%d firmware files (fonts, certificates, music decoder)' % len(todo))

def pictures(app, g):
    """the home screen icon and background from the disc's own picture, in place of the plain icon of the release"""
    try:
        i, b = icon.make(g.read(g.names['/ps3_game/pic1.png']))
        for f, d in (('icon0.png', i), ('pic0.png', b), ('pic1.png', b)): open(app + '/sce_sys/' + f, 'wb').write(d)
        print('home screen pictures made')
    except Exception as e: print('the home screen pictures could not be made from the disc (%s), the plain icon stays' % e)

def add(app, game, rpcs3, elf, flash):
    if not os.path.isfile(app + '/eboot.bin'): sys.exit('no eboot.bin in %s: this has to be the %s folder of the release' % (app, T))
    print('checking your copy of the game'); g = disc.open_game(game); todo = [(n, app + '/disc/' + wanted(n)) for n in g.files if wanted(n)]
    if sum(g.size(n) for n, t in todo if t.endswith('/ms2.psarc')) != 4811608561 or sum(t.endswith('.bik') for _, t in todo) < 40 or sum(t.endswith('.ttf') for _, t in todo) < 8: sys.exit('files are missing in ' + game)
    todo = [(n, t) for n, t in todo if not (os.path.isfile(t) and os.path.getsize(t) == g.size(n))]; size = sum(g.size(n) for n, _ in todo)
    if shutil.disk_usage(app).free < size + (1 << 28): sys.exit('not enough room: %.1f GB needed' % (size / 1e9))
    with tempfile.TemporaryDirectory() as tmp:
        elf = elf or decrypt(g.read(g.boot), rpcs3, tmp)
        if hashlib.sha256(open(elf, 'rb').read()).hexdigest() != ELF_SHA: sys.exit('the decrypted program is not the expected one (BCES00129 version 01.00)')
        os.makedirs(app + '/disc/PS3_GAME/USRDIR', exist_ok=True); shutil.copyfile(elf, app + '/disc/PS3_GAME/USRDIR/EBOOT.elf')
    firmware(flash or os.path.join(rpcs3, 'dev_flash'), app); pictures(app, g); done = 0
    for i, (n, t) in enumerate(todo): print('\r%d of %d files, %.1f of %.1f GB ' % (i + 1, len(todo), done / 1e9, size / 1e9), end='', flush=True); disc.copy(g, n, t); done += g.size(n)
    print('\ndone. Copy the whole folder to /data/homebrew/ on the PS5: ' + app)

def package(work, libc):
    """used by build.sh: the app without any game file"""
    app = work + '/dist/' + T; shutil.rmtree(work + '/dist', ignore_errors=True); shutil.copytree(HERE + '/package', app); os.makedirs(app + '/sce_module', exist_ok=True)
    shutil.copyfile(work + '/eboot.bin', app + '/eboot.bin'); shutil.copyfile(libc, app + '/sce_module/libc.prx'); keep = ('spirv-cache', 'user', 'hdd0', 'hdd1')
    for d in keep: os.makedirs(app + '/' + d, exist_ok=True); open(app + '/' + d + '/readme.txt', 'w').write('keep this folder\n')
    for f in ('setup.py', 'lift/disc.py', 'lift/icon.py', 'README.md', 'LICENSE', 'THIRD_PARTY.md'): shutil.copyfile(HERE + '/' + f, work + '/dist/' + os.path.basename(f))
    # nothing of the game may be in here, whatever happened to the folder before
    known = {'eboot.bin', 'ms-env.txt', 'sce_module/libc.prx', 'sce_sys/param.json', 'sce_sys/icon0.png'} | {d + '/readme.txt' for d in keep}
    have = {os.path.relpath(os.path.join(r, f), app).replace(os.sep, '/') for r, _, fs in os.walk(app) for f in fs}
    if have != known: sys.exit('unexpected files in the package: %s' % sorted(have ^ known))
    shutil.make_archive(work + '/' + T, 'zip', work + '/dist'); print('app:', app); print('release:', work + '/' + T + '.zip', os.path.getsize(work + '/' + T + '.zip') // 1000000, 'MB')

if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'package': package(*sys.argv[2:]); sys.exit()
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); p.add_argument('app'); p.add_argument('game'); p.add_argument('rpcs3', nargs='?'); p.add_argument('--elf'); p.add_argument('--flash')
    a = p.parse_args()
    if not a.rpcs3 and not (a.elf and a.flash): p.error('give the RPCS3 folder, or both --elf and --flash')
    add(os.path.abspath(a.app), a.game, a.rpcs3, a.elf, a.flash)
