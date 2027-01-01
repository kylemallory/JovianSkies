#!/usr/bin/env python3
"""plume.py <folder>: how much of each thruster jet (a 15 degree cone, 6 m long) runs into the ship. Run it from the repository root."""
import json,sys,math,numpy as np
V=sys.argv[1]; s=json.load(open(V+"/ships/metis-2.ship.json")); import os
def part(i):
    for r in (V,"assets"):
        if os.path.exists(f"{r}/parts/{i}/part.json"): return f"{r}/parts/{i}"
def rot(r):
    x,y,z=[math.radians(q) for q in r]; c,S=math.cos,math.sin
    X=np.array([[1,0,0],[0,c(x),-S(x)],[0,S(x),c(x)]]);Y=np.array([[c(y),0,S(y)],[0,1,0],[-S(y),0,c(y)]]);Z=np.array([[c(z),-S(z),0],[S(z),c(z),0],[0,0,1]]); return Z@Y@X
def mat(p=(0,0,0),r=(0,0,0),k=1,mir=None):
    M=np.eye(4); A=rot(r)*k
    if mir=="x": A=A@np.diag([-1,1,1])
    M[:3,:3]=A; M[:3,3]=p; return M
def mesh(i):
    d=part(i); T=[]
    for g in json.load(open(d+"/part.json"))["geometry"]:
        if g.get("visible") in("first-person","interior"): continue
        U=[];F=[]
        for l in open(d+"/"+g["mesh"]):
            w=l.split()
            if not w: continue
            if w[0]=="v": U.append([float(q) for q in w[1:4]])
            elif w[0]=="f": F.append([int(q.split("/")[0])-1 for q in w[1:4]])
        T.append(np.array(U)[F])
    return np.concatenate(T)
W={};P={};tri=[];own=[];names=[]
for n in s["nodes"]:
    M=W.get(n.get("parent"),np.eye(4)); pp=P.get(n.get("parent"))
    if n.get("socket") and pp:
        so=next((q for q in json.load(open(part(pp)+"/part.json")).get("sockets",[]) if q["id"]==n["socket"]),None)
        if so: M=M@mat(so["pos"],so.get("rot",(0,0,0)))
    M=M@mat(n.get("pos",(0,0,0)),n.get("rot",(0,0,0)),n.get("scale",1),n.get("mirror")); W[n["id"]]=M; P[n["id"]]=n.get("part")
    if n.get("visible") or not n.get("part"): continue
    t=mesh(n["part"]); t=t@M[:3,:3].T+M[:3,3]; tri.append(t); own+=[len(names)]*len(t); names.append(n["id"])
tri=np.concatenate(tri); own=np.array(own)
def cast(o,d,skip=(),L=6.):
    k=~np.isin(own,[names.index(q) for q in skip if q in names]); T=tri[k]; w=own[k]; a=T[:,0];u=T[:,1]-a;v=T[:,2]-a
    h=np.cross(d,v);det=(u*h).sum(1);ok=abs(det)>1e-12; inv=np.where(ok,1/np.where(ok,det,1),0); q0=o-a; x=(q0*h).sum(1)*inv; q=np.cross(q0,u); y=(q*d).sum(1)*inv; t=(v*q).sum(1)*inv
    m=ok&(x>=0)&(y>=0)&(x+y<=1)&(t>.01)&(t<L)
    if not m.any(): return None
    i=np.where(m)[0][t[m].argmin()]; return names[w[i]],float(t[i])
def plume(o,d,skip,half=15):   # share of a 15 degree cone that meets the ship within 6 m
    d=d/np.linalg.norm(d); a=np.cross(d,[.3,1,.2]); a/=np.linalg.norm(a); b=np.cross(d,a); hit={};n=0
    for r,k in((0,1),(.4,6),(.8,10)):
        for j in range(k):
            f=2*math.pi*j/k; e=d+math.tan(math.radians(half))*r*(a*math.cos(f)+b*math.sin(f)); n+=1; c=cast(o,e/np.linalg.norm(e),skip)
            if c: q=hit.setdefault(c[0],[0,9]); q[0]+=1; q[1]=min(q[1],c[1])
    return sum(q[0] for q in hit.values())/n,{k:(q[0],round(q[1],2)) for k,q in hit.items()}
JET={"out":(1,0,0),"up":(0,1,0),"down":(0,-1,0),"fore":(0,0,1),"aft":(0,0,-1)}
if __name__=="__main__":
    for i in ("noz","nozzle_L","sight_ring","rcs_aft_top","rcs_fore_L","arm_L","coilgun_L"):
        if i in names: t=tri[own==names.index(i)].reshape(-1,3); print(i,t.min(0).round(2),t.max(0).round(2))
    for p in ("rcs_aft_top","rcs_aft_bottom","rcs_fore_L","rcs_fore_R"):
        M=W[p]
        for j,v in JET.items():
            d=M[:3,:3]@np.array(v,float); o=M[:3,3]+d*.17; f,h=plume(o,d,(p,)); print(p,j,"blocked %.0f%%"%(100*f),h)
