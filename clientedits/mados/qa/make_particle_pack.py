"""A test pack for scenarios/hd_particles.lua: six objects of the dev realm in the bodies of Forever models whose particles use
three textures, as centurion/eternity/tools/art/convert_m2.py converts them. Nothing in it is meant for players.

  python make_particle_pack.py <out.MPQ>      (packs on the server, as the Eternity packs are; needs the Pageant key)

run_particles.ps1 puts it in the Data folder of a profile of its own."""
import os, shutil, struct, sys, tempfile

ART = r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools\art'      # not in git
sys.path[:0] = [ART, os.path.join(os.path.dirname(ART), 'world')]
import build_art as B
# object model of an existing dev-realm object -> Forever model
SWAP={r'world\goober\g_torch01.m2':3015733, r'world\generic\activedoodads\spellportals\mageportal_darnassus.m2':5870480,
 r'world\generic\activedoodads\spellportals\mageportal_ironforge.m2':1387276, r'world\goober\g_bonfire.m2':1098889,
 r'world\generic\activedoodads\spellportals\mageportal_thunderbluff.m2':977051, r'world\generic\activedoodads\spellportals\mageportal_undercity.m2':3635056}
if __name__=='__main__':
    OUT = tempfile.mkdtemp(prefix='qa-particles-'); B.start(); B.OUT=OUT; tex={}
    for to,fid in SWAP.items():
        size,note,t=B.model(to,fid); tex.update(t)
        d=open(os.path.join(OUT,to),'rb').read(); c,o=struct.unpack_from('<2I',d,8); more=d[o:o+c].partition(b'\0')[2]
        box=struct.unpack_from('<7f',d,160); print(fid,to,size,'records',struct.unpack_from('<H',more,4)[0] if more else 0,'box',[round(v,1) for v in box],note)
    for n,f in sorted(tex.items()): print('  ',B.tex_job((n,f)))
    import pack; pack.main(os.path.abspath(sys.argv[1]), [OUT]); shutil.rmtree(OUT)
