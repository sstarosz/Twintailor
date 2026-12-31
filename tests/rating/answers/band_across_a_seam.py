# The right answer of the rating's "Band across a seam", fold 90 and 170 degrees (meeting() in ClothPhysics.cpp): how much
# of a seam's fold is left 12 cm under a band that holds the pieces flat, over 2.6 cm to each side.
# The least energy of half of the set-up (x >= 0), mirrored at the seam, without the solver: a membrane with the fabric's
# stiffness along warp and weft and in shear, bending 1/2 B |II|^2, and weight. Needs numpy and scipy.
#
# Part of the fold that is left, by the grid's cell (run 2026-12-31):
#   cell mm      10     5      3.33   2.5    2      1.67   1.25
#   90 degrees   0.166  0.205  0.225  0.235  0.242  0.245  0.249
#   170 degrees  0.162  0.214  0.239  0.255  0.262  0.267
# Each halving of the cell adds about half of what the last one added: it ends near 0.26 and 0.29. The rating asks 0.28.
import numpy as np, sys
from scipy.optimize import minimize
def run(fold,h,start=None,B=5e-6,g=0.2*9.81,E=(4905.,9810.),G=105.,band=.05,tall=.12,wide=.12):
    phi=np.radians(fold); nx=round(wide/h);ny=round(tall/h);nb=round(band/h);X=nx+1;Y=ny+nb+1
    xs=np.arange(X)*h; ys=(np.arange(Y)-ny)*h
    wx=np.full(X,h);wx[[0,-1]]/=2; wy=np.full(Y,h);wy[[0,-1]]/=2
    M=g*np.outer(wy,wx); s=np.where(ys<-1e-9,1.,np.where(ys<1e-9,.5,0.))
    P0=np.zeros((Y,X,3));P0[...,0]=xs;P0[...,1]=ys[:,None]
    if start is None: P=P0.copy(); P[...,2]=np.sin(min(phi/2,.6)*.3)*xs*np.clip(-ys/tall,0,1)[:,None]
    else:
        P=np.stack([np.stack([np.interp(xs,start[0],r) for r in np.stack([np.interp(ys,start[1],start[2][:,i,k]) for i in range(len(start[0]))],1)]) for k in range(3)],-1)
    free=np.ones((Y,X,3),bool); free[-1]=False; free[:,0,0]=False; free[-1,:,:]=False
    P[-1]=P0[-1];P[:,0,0]=0
    def fun(v):
        Q=P.copy();Q[free]=v; D=np.zeros_like(Q);e=0.
        a=Q[:,1:]-Q[:,:-1];L=np.linalg.norm(a,axis=2);st=L/h-1;k=E[0]*h*wy[:,None]
        e+=.5*(k*st**2).sum();f=(k*st/L/h)[...,None]*a;D[:,1:]+=f;D[:,:-1]-=f
        a=Q[1:]-Q[:-1];L=np.linalg.norm(a,axis=2);st=L/h-1;k=E[1]*h*wx[None]
        e+=.5*(k*st**2).sum();f=(k*st/L/h)[...,None]*a;D[1:]+=f;D[:-1]-=f
        u=(Q[1:,1:]-Q[1:,:-1]+Q[:-1,1:]-Q[:-1,:-1])/2/h;w=(Q[1:,1:]+Q[1:,:-1]-Q[:-1,1:]-Q[:-1,:-1])/2/h
        c=(u*w).sum(2);e+=.5*G*h*h*(c**2).sum();q=G*h*c[...,None]/2
        D[1:,1:]+=q*(w+u);D[1:,:-1]+=q*(-w+u);D[:-1,1:]+=q*(w-u);D[:-1,:-1]+=q*(-w-u)
        a=(Q[:,2:]-2*Q[:,1:-1]+Q[:,:-2]);k=B*wy[:,None,None]/h**3;e+=.5*(k*a*a).sum();f=k*a;D[:,2:]+=f;D[:,:-2]+=f;D[:,1:-1]-=2*f
        a=(Q[2:]-2*Q[1:-1]+Q[:-2]);k=B*wx[None,:,None]/h**3;e+=.5*(k*a*a).sum();f=k*a;D[2:]+=f;D[:-2]+=f;D[1:-1]-=2*f
        a=Q[1:,1:]-Q[1:,:-1]-Q[:-1,1:]+Q[:-1,:-1];k=2*B/h/h;e+=.5*k*(a*a).sum();f=k*a;D[1:,1:]+=f;D[1:,:-1]-=f;D[:-1,1:]-=f;D[:-1,:-1]+=f
        dx=Q[:,1,0]-Q[:,0,0];dz=Q[:,1,2]-Q[:,0,2];t=np.arctan2(dz,dx);r=2*t-s*phi;k=B*wy/h
        e+=.25*(k*r*r).sum();f=k*r;R=dx*dx+dz*dz
        D[:,1,0]+=f*-dz/R;D[:,0,0]-=f*-dz/R;D[:,1,2]+=f*dx/R;D[:,0,2]-=f*dx/R
        e+=(M*Q[...,1]).sum();D[...,1]+=M
        return e*1e6,D[free]*1e6
    if '--check' in sys.argv:
        v=P[free]+1e-4*np.random.rand(free.sum());d=np.random.rand(v.size)-.5;_,gr=fun(v);print('grad',(fun(v+1e-8*d)[0]-fun(v-1e-8*d)[0])/2e-8,gr@d)
    for _ in range(6):
        o=minimize(fun,P[free],jac=True,method='L-BFGS-B',options=dict(maxiter=20000,maxfun=30000,maxcor=40,ftol=1e-15,gtol=1e-7)); P[free]=o.x
    m=[np.interp(.026,xs,P[0,:,k]-P[0,0,k]) for k in (0,2)]
    return np.degrees(2*np.arctan2(m[1],m[0])),o.fun,np.abs(o.jac).max(),(xs,ys,P)
if __name__=='__main__':
    for fold in (5,45,90,170):
        st=None
        for h in (.01,.005,.0033333333):
            t,e,gm,st=run(fold,h,st);print(fold,h,'turn %.2f part %.3f energy %.5f grad %.1e'%(t,t/fold,e,gm),flush=True)
