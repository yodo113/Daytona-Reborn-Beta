"""Private local assembly and ROM-free native smoke test. 0.18 Mac M1-R2."""
import argparse, hashlib, json, os, platform, plistlib, shutil, struct, subprocess, sys, tempfile
from pathlib import Path, PurePosixPath
KIT = Path(__file__).resolve().parent
APP = 'Daytona Reborn 0.18 Mac M1-R2.app'
REF = 'bfd31f2aebe26cef4942da0a7adaab5bca7c1a67'
CM_URL = ('https://files.pythonhosted.org/packages/7f/09/516b0d709672bc430eb13278f0316acd34869269447744f5d136daeef689/'
          'cmake-3.31.6-py3-none-macosx_10_10_universal2.whl')
CM_SHA = 'da9d4fd9abd571fd016ddb27da0428b10277010b23bb21e3678f8b9e96e1686e'

def step(s): print(s, flush=True)
def readjson(p): return json.loads(p.read_bytes())
def filehash(f):
    h = hashlib.sha256()
    for block in iter(lambda: f.read(1024*1024), b''): h.update(block)
    return h.hexdigest()
def verify_copy(root, row, dest):
    p=PurePosixPath(row['path'])
    if p.is_absolute() or '..' in p.parts or not p.parts or str(p)!=row['path']:raise ValueError('Chemin inattendu')
    src=root.joinpath(*p.parts)
    if src.resolve(strict=True)!=src or not src.is_file():raise ValueError('Lien ou fichier inattendu : '+str(p))
    dst=dest.joinpath(*p.parts)
    dst.parent.mkdir(parents=True,exist_ok=True)
    with src.open('rb') as f, dst.open('xb') as out:
        if os.fstat(f.fileno()).st_size!=row['bytes']:raise ValueError('Taille incorrecte : '+str(p))
        h=hashlib.sha256()
        for block in iter(lambda:f.read(1024*1024),b''):h.update(block);out.write(block)
        if h.hexdigest()!=row['sha256']:raise ValueError('Empreinte incorrecte : '+str(p))
def prepare(source,dest):
    source=source.resolve(strict=True)
    manifest=readjson(KIT/'sources.json')
    if manifest['commit']!=REF or dest.exists():raise ValueError('Source ou destination incorrecte')
    dest.mkdir(mode=0o700)
    for row in manifest['files']:verify_copy(source,row,dest)
    for row in readjson(KIT/'candidat.json'):
        p=PurePosixPath(row['path'])
        if p.is_absolute() or '..' in p.parts or not p.parts or str(p)!=row['path']:raise ValueError('Chemin de couche inattendu')
        target=dest.joinpath(*p.parts)
        if target.exists():target.unlink()
        verify_copy((KIT/'modifications').resolve(),row,dest)
def pick(kind,prompt):
    out=subprocess.check_output(['/usr/bin/osascript','-e',f'POSIX path of (choose {kind} with prompt "{prompt}")'],text=True)
    return Path(out.rstrip('\n')).resolve(strict=True)
def choose_rom(p):
    if not p.is_file() or p.name.lower() not in ('daytona.zip','daytona.7z') or any(ord(c)<32 for c in str(p)):
        raise ValueError('Choisis ta propre archive arcade Daytona révision A.')
    return p
def cmake(temp):
    current=shutil.which('cmake')
    if current:
        v=subprocess.run([current,'--version'],text=True,stdout=subprocess.PIPE,check=True).stdout.splitlines()[0].split()[-1].split('.')
        if tuple(map(int,v[:2]))>=(3,20):return str(Path(current).resolve())
    archive=temp/'cmake.whl';tools=temp/'cmake-local'
    subprocess.run(['/usr/bin/curl','--fail','--silent','--show-error','--retry','2','--output',archive,CM_URL],check=True)
    with archive.open('rb') as f:
        if filehash(f)!=CM_SHA:raise ValueError('Empreinte CMake incorrecte')
    subprocess.run(['/usr/bin/ditto','-x','-k',archive,tools],check=True)
    return str(tools/'cmake/data/bin/cmake')
def icon(ico,out):
    data=ico.read_bytes();types={16:b'icp4',32:b'icp5',64:b'icp6',128:b'ic07',256:b'ic08'};frames=[]
    for i in range(struct.unpack_from('<H',data,4)[0]):
        side,size,pos=struct.unpack_from('<B7xII',data,6+i*16);kind=types.get(side or 256);png=data[pos:pos+size]
        if kind:
            if len(png)!=size or not png.startswith(b'\x89PNG\r\n\x1a\n'):raise ValueError('Icône RUA invalide')
            frames.append(kind+struct.pack('>I',size+8)+png)
    if not frames:raise ValueError('Icône vide')
    b=b''.join(frames);out.write_bytes(b'icns'+struct.pack('>I',len(b)+8)+b)
def stage(src,exe,app):
    contents=app/'Contents';resources=contents/'Resources'
    resources.mkdir(parents=True);(contents/'MacOS').mkdir();shutil.copy2(exe,contents/'MacOS/daytona')
    info=dict(CFBundleExecutable='daytona',CFBundlePackageType='APPL',CFBundleIdentifier='com.retroupgradeatelier.daytona-reborn.mac018.m1r2',
        CFBundleShortVersionString='0.18',CFBundleVersion='18.2',CFBundleName='Daytona Reborn 0.18 Mac M1-R2',CFBundleIconFile='rua.icns',
        NSHighResolutionCapable=True,SDL_FILESYSTEM_BASE_DIR_TYPE='resource',
        NSLocalNetworkUsageDescription='Jouer à Daytona avec les autres appareils de ton réseau local.')
    (contents/'Info.plist').write_bytes(plistlib.dumps(info))
    (resources/'rua-mac-018-m1-r2.txt').write_text('0.18 Mac M1-R2\n'+REF+'\n')
    icon(src/'assets/windows/rua.ico',resources/'rua.icns')
    shutil.copytree(src/'lang',resources/'lang')
    for n in ('hud-preview.bmp','sakura-branches.bin','allee-lointaine.bin'):shutil.copyfile(src/'assets'/n,resources/n)
    subprocess.run([sys.executable,'-B',str(src/'scripts/unpack_billboard.py'),str(src/'assets/billboard/rua-96.rgba.zlib'),str(resources/'rua-96.bin')],check=True)
    return contents/'MacOS/daytona'
def check_runtime_links(otool_output):
    lines=otool_output.splitlines()
    if not lines or not lines[0].endswith(':') or len(lines)<2:raise ValueError('Aucune dépendance Mach-O lisible')
    for line in lines[1:]:
        dep=line.strip().partition(' (compatibility version')[0]
        if not (dep.startswith('/System/Library/') or dep.startswith('/usr/lib/')):raise ValueError('Bibliothèque hors système non embarquée : '+dep)
def verify_mac(app,arch):
    exe=app/'Contents/MacOS/daytona'
    archs=subprocess.check_output(['/usr/bin/lipo','-archs',exe],text=True).split()
    if archs!=[arch]:raise ValueError('Architecture du binaire inattendue : '+' '.join(archs))
    check_runtime_links(subprocess.check_output(['/usr/bin/otool','-L',exe],text=True))
    for cmd in (['/usr/bin/plutil','-lint',app/'Contents/Info.plist'],
        ['/usr/bin/codesign','--force','--sign','-','--timestamp=none',app],
        ['/usr/bin/codesign','--verify','--strict',app],
        [exe,'--check-mac-bundle']):subprocess.run(cmd,check=True)
def install_exclusive(staged,holder,rom,run):
    holder.mkdir(mode=0o700,exist_ok=False)
    final=holder/APP
    try:
        staged.rename(final)
        step('5/5 · Contrôle et enregistrement local de la ROM.')
        run(final/'Contents/MacOS/daytona','--check-mac-bundle')
        run(final/'Contents/MacOS/daytona','--mac-register-local-rom',rom)
    except Exception:
        if final.exists() and not staged.exists():final.rename(staged)
        holder.rmdir()
        raise
def main():
    if sys.platform!='darwin':raise ValueError('macOS requis. Rien à installer sur cette machine.')
    args=argparse.ArgumentParser()
    args.add_argument('--sonde',action='store_true')
    args.add_argument('--source',type=Path)
    opts=args.parse_args();probe=opts.sonde
    if opts.source and not probe:raise ValueError('--source est réservé à la sonde de développeur')
    arch=platform.machine()
    if arch not in ('arm64','x86_64'):raise ValueError('Architecture non couverte : '+arch)
    if arch=='x86_64' and subprocess.run(['/usr/sbin/sysctl','-in','sysctl.proc_translated'],capture_output=True,text=True).stdout.strip()=='1':
        raise ValueError('Rouvre dans une session native Apple Silicon, sans Rosetta.')
    step('0.18 Mac M1-R2 : aucun réglage de sécurité modifié, aucune donnée de jeu envoyée.')
    target_dir=Path.home()/'Applications';holder=target_dir/'RUA Daytona Mac 0.18 M1-R2';dest=holder/APP
    if not probe:
        if holder.exists() or holder.is_symlink():raise ValueError('Cette version existe déjà. Aucun remplacement : '+str(holder))
        target_dir.mkdir(exist_ok=True)
    source=opts.source if opts.source else pick('folder','1. Choisis les sources officielles 0.18 décompressées (CMakeLists.txt).')
    rom=None if probe else choose_rom(pick('file','2. Choisis ta propre archive arcade Daytona révision A.'))
    with tempfile.TemporaryDirectory(prefix='daytona-mac-018-') as td:
        t=Path(td);src=t/'Source';build=t/'build'
        step('1/5 · Vérification et copie séparée.');prepare(source,src)
        step('2/5 · Préparation des outils libres épinglés.');cm=cmake(t);env=os.environ.copy()
        env.update(PATH=str(Path(cm).parent)+os.pathsep+env.get('PATH',''),CMAKE_BUILD_PARALLEL_LEVEL='4')
        def run(*a):subprocess.run(a,cwd=src,env=env,check=True)
        run(sys.executable,'-B','scripts/setup.py','--no-build')
        if probe:shutil.copytree(KIT/'sonde-inerte',build/'gen')
        run(cm,'-S',src,'-B',build,'-G','Unix Makefiles','-DCMAKE_BUILD_TYPE=Release','-DM2_ROMSET=daytona',
            '-DCMAKE_OSX_ARCHITECTURES='+arch,'-DM2_RAY_TRACING=OFF','-DM2_RTX_DYNAMIC_VIBRANCE=OFF')
        if probe:
            step('3/5 · Liaison sans ROM, points d’entrée de test inertes. Aucun jeu produit.')
            run(cm,'--build',build,'--target','m2import','daytona','--parallel','4')
            invalid=t/'invalid.zip';invalid.write_bytes(b'Not a ROM or archive')
            r=subprocess.run([build/'m2import',invalid,t/'rejected'],cwd=src,capture_output=True)
            if r.returncode!=1:raise ValueError('Échec du témoin archive invalide')
            app=t/APP;stage(src,build/'daytona',app);verify_mac(app,arch)
            moved=t/'Déplacée';moved.mkdir();app=app.rename(moved/APP)
            run(app/'Contents/MacOS/daytona','--check-mac-bundle')
            step('Sonde réussie sur '+arch+' : liaison, signature locale et ressources après déplacement ; ni course ni GPU testés.')
            return
        step('3/5 · Validation locale de la ROM, puis construction du jeu.')
        run(cm,'--build',build,'--target','m2import','--parallel','4');run(build/'m2import',rom,build/'rom_cache/daytona')
        run(sys.executable,'-B','scripts/recompile.py','--set','daytona','--build-dir',build,'--game-only')
        step('4/5 · Assemblage et vérification de l’application et de ses bibliothèques.')
        with tempfile.TemporaryDirectory(prefix='.daytona-m1-r2-',dir=target_dir) as stage_dir:
            app=Path(stage_dir)/APP;stage(src,build/'daytona',app);verify_mac(app,arch)
            install_exclusive(app,holder,rom,run)
    step('Application locale créée : '+str(dest)+'\nAucune course exécutée. Ne partage pas cette application privée.')
    subprocess.run(['/usr/bin/open','-R',dest],check=False)
if __name__=='__main__':
    try:main()
    except (OSError,ValueError,subprocess.CalledProcessError) as e:
        print('Installation arrêtée : '+str(e),file=sys.stderr);sys.exit(2)
