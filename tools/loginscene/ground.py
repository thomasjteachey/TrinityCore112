import sys, numpy as np, wowdata as W
T=W.load_terrain("PVPZone03",[(x,y) for x in range(27,31) for y in range(27,31)])
def height(X,Y):
    for t in T.values():
        for c in t["MCNK"]:
            xs,ys,outer,_=W.chunk_grid(c)
            if xs[-1]<=X<=xs[0] and ys[-1]<=Y<=ys[0]:
                r=(xs[0]-X)/W.UNIT; k=(ys[0]-Y)/W.UNIT; r0=min(int(r),7); k0=min(int(k),7); fr=r-r0; fk=k-k0
                return float(outer[r0,k0]*(1-fr)*(1-fk)+outer[r0+1,k0]*fr*(1-fk)+outer[r0,k0+1]*(1-fr)*fk+outer[r0+1,k0+1]*fr*fk)
if __name__=="__main__":
    for X in range(950,1560,50):
        print(X,[round(height(X,Y),1) for Y in (1400,1430,1460,1490,1520)])
