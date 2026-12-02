# What does an app declare about screens, touch, TV and orientation? Reads the binary AndroidManifest.xml.
import sys, zipfile, struct, io, collections
def parse(m):
    pos=8; S=[]; rm=[]; tags=[]
    while pos+8<=len(m):
        typ,hs,size=struct.unpack_from('<HHI',m,pos)
        if size<=0: break
        if typ==1:
            n,_,flags,ss,_=struct.unpack_from('<IIIII',m,pos+8); u8=flags&0x100
            for o in struct.unpack_from('<%dI'%n,m,pos+28):
                p=pos+ss+o
                try:
                    if u8:
                        l=m[p]; p+=1
                        if l&0x80: p+=1
                        l=m[p]; p+=1
                        if l&0x80: l=((l&0x7f)<<8)|m[p]; p+=1
                        S.append(m[p:p+l].decode('utf-8','replace'))
                    else:
                        l=struct.unpack_from('<H',m,p)[0]; p+=2
                        if l&0x8000: l=((l&0x7fff)<<16)|struct.unpack_from('<H',m,p)[0]; p+=2
                        S.append(m[p:p+2*l].decode('utf-16le','replace'))
                except Exception: S.append('')
        elif typ==0x180: rm=list(struct.unpack_from('<%dI'%((size-8)//4),m,pos+8))
        elif typ==0x102:
            _,_,ns,name,astart,asize,acount=struct.unpack_from('<IIIIHHH',m,pos+8); ap=pos+16+astart; d={}
            for i in range(acount):
                ans,an,raw,_,_,dt,data=struct.unpack_from('<IIIHBBI',m,ap+i*asize)
                d[S[an] if an<len(S) else an]=(S[raw] if dt==3 and raw<len(S) else data)
            tags.append((S[name],d))
        pos+=size
    return tags
ORI={0:'landscape',1:'PORTRAIT',6:'sensorLandscape',7:'SENSOR_PORTRAIT',11:'userLandscape',12:'USER_PORTRAIT',9:'REVERSE_PORTRAIT',14:'locked',5:'nosensor'}
for f in sys.argv[1:]:
    z=zipfile.ZipFile(f); m=None
    if 'AndroidManifest.xml' in z.namelist(): m=z.read('AndroidManifest.xml')
    else:
        for n in z.namelist():
            if n.endswith('.apk') and 'config' not in n:
                m=zipfile.ZipFile(io.BytesIO(z.read(n))).read('AndroidManifest.xml'); break
    tags=parse(m); print('=====',f.split('/')[-1])
    man=[d for t,d in tags if t=='manifest'][0]; print(' package',man.get('package'),'version',man.get('versionName'))
    feats=[(d.get('name'),d.get('required',0xffffffff)) for t,d in tags if t=='uses-feature']
    req=[n for n,r in feats if r!=0]; opt=[n for n,r in feats if r==0]
    print(' REQUIRED features:',req); print(' optional features:',[o for o in opt if any(k in str(o) for k in ('touch','leanback','camera','telephony','microphone','faketouch','screen','bluetooth'))])
    print(' supports-screens:',[d for t,d in tags if t=='supports-screens'] or 'not declared (defaults: all sizes)')
    app=[d for t,d in tags if t=='application'][0]; print(' application: resizeableActivity=',app.get('resizeableActivity','unset'),' banner(TV)=','yes' if 'banner' in app else 'no')
    cats=[d.get('name') for t,d in tags if t=='category']; print(' LEANBACK_LAUNCHER (TV launcher entry):','android.intent.category.LEANBACK_LAUNCHER' in cats)
    acts=[d for t,d in tags if t in('activity','activity-alias')]; c=collections.Counter(ORI.get(d.get('screenOrientation'),'unspecified/other') if 'screenOrientation' in d else 'unspecified/other' for d in acts)
    print(' activities:',len(acts),' orientation declarations:',dict(c))
    # launcher activity: the activity preceding the LAUNCHER category
    last=None; launch=None
    for t,d in tags:
        if t in('activity','activity-alias'): last=d
        if t=='category' and d.get('name')=='android.intent.category.LAUNCHER' and launch is None: launch=last
    if launch: print(' launcher activity:',str(launch.get('name'))[-50:],'orientation=',ORI.get(launch.get('screenOrientation'),launch.get('screenOrientation','unspecified')))
