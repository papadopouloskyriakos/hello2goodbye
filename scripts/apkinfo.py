# Inspect an APK / XAPK / APKS: ABIs present and minSdk/targetSdk/versionName from the binary manifest.
import sys, zipfile, struct, io, collections
def axml_attrs(m):
    # returns dict for attributes of interest, resolving by resource id
    want={0x0101020c:'minSdk',0x01010270:'targetSdk',0x0101021b:'versionCode',0x0101021c:'versionName'}
    pos=8; strings=[]; resmap=[]; out={}
    while pos+8<=len(m):
        typ,hs,size=struct.unpack_from('<HHI',m,pos)
        if size<=0: break
        if typ==0x0001:
            n,_,flags,sstart,_=struct.unpack_from('<IIIII',m,pos+8); utf8=flags&0x100
            offs=struct.unpack_from('<%dI'%n,m,pos+28)
            for o in offs:
                p=pos+sstart+o
                try:
                    if utf8:
                        l=m[p]; p+=1
                        if l&0x80: p+=1
                        l=m[p]; p+=1
                        if l&0x80: l=((l&0x7f)<<8)|m[p]; p+=1
                        strings.append(m[p:p+l].decode('utf-8','replace'))
                    else:
                        l=struct.unpack_from('<H',m,p)[0]; p+=2
                        if l&0x8000: l=((l&0x7fff)<<16)|struct.unpack_from('<H',m,p)[0]; p+=2
                        strings.append(m[p:p+2*l].decode('utf-16le','replace'))
                except Exception: strings.append('')
        elif typ==0x0180:
            resmap=list(struct.unpack_from('<%dI'%((size-8)//4),m,pos+8))
        elif typ==0x0102:
            _,_,ns,name,astart,asize,acount=struct.unpack_from('<IIIIHHH',m,pos+8)
            ap=pos+16+astart
            for i in range(acount):
                ans,an,raw,_,_,dt,data=struct.unpack_from('<IIIHBBI',m,ap+i*asize)
                rid=resmap[an] if an<len(resmap) else 0
                if rid in want and want[rid] not in out:
                    out[want[rid]]=strings[raw] if dt==3 and raw<len(strings) else data
        pos+=size
    return out
def scan(zf,label,abis,info):
    for n in zf.namelist():
        if n.startswith('lib/') and n.count('/')>=2: abis[n.split('/')[1]]+=1
        if n=='AndroidManifest.xml' and not info:
            info.update(axml_attrs(zf.read(n)))
for f in sys.argv[1:]:
    abis=collections.Counter(); info={}; splits=[]
    z=zipfile.ZipFile(f); scan(z,f,abis,info)
    for n in z.namelist():
        if n.endswith('.apk'):
            splits.append(n); inner=zipfile.ZipFile(io.BytesIO(z.read(n))); i2={}
            scan(inner,n,abis,i2)
            if 'minSdk' in i2 and ('minSdk' not in info or 'base' in n or n.count('config')==0): info.update(i2)
    print(f.split('/')[-1]); print('  manifest:',info); print('  native-lib ABIs (file counts):',dict(abis))
    if splits: print('  splits:',[s for s in splits if 'config' in s and any(a in s for a in ('arm','x86'))] or splits[:6])
