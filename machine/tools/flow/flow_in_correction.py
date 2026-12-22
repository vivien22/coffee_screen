#!/usr/bin/env python3
"""The correction of the In flow sensor from weighed points: the fit, and its chart.

    python tools/flow/flow_in_correction.py docs/calibration/flow_in_out_2026-12-22.csv [chart.png]

Reads the points kept of the series closed_weighed and open_weighed (the flow read by In with FLOW_K_FACTOR_IN, the flow weighed by
the scale, the pressure), fits  real = gain x In + offset + slope x max(0, bar - PRESSURE_FROM)  by least squares and prints the
constants of src/common/config/Tuning.h (FLOW_IN_*). With a second argument it draws the error of In before and after (needs Pillow:
on this PC /c/Espressif/tools/python/python).
"""
import csv, math, sys

P0 = 5.0   # bar: no effect of the pressure was seen under it (FLOW_IN_PRESSURE_FROM_BAR)

closed, opened = [], []
for row in csv.DictReader(open(sys.argv[1], encoding='utf-8'), delimiter=';'):
    if row['kept'] != 'yes' or not row['scale_g_s']:
        continue
    point = (float(row['in_ml_s']), float(row['scale_g_s']), (float(row['bar_min']) + float(row['bar_max'])) / 2)
    if row['series'] == 'closed_weighed': closed.append(point)
    if row['series'] == 'open_weighed': opened.append(point)

def solve(A, y):
    n = len(A[0]); M = [[sum(r[i] * r[j] for r in A) for j in range(n)] + [sum(r[i] * v for r, v in zip(A, y))] for i in range(n)]
    for i in range(n):
        p = M[i][i]; M[i] = [v / p for v in M[i]]
        for k in range(n):
            if k != i: f = M[k][i]; M[k] = [u - f * w for u, w in zip(M[k], M[i])]
    return [M[i][n] for i in range(n)]

pts = closed + opened
a, b, c = solve([[x, 1, max(0, p - P0)] for x, _, p in pts], [t for _, t, _ in pts])
def corr(x, p): return a * x + b + c * max(0, p - P0) if x > 0 else 0.0

print('real = %.3f x In + %.3f + %.4f x max(0, bar - %.0f)   (%d points)' % (a, b, c, P0, len(pts)))
for name, s in (('valve closed', closed), ('valve open', opened)):
    raw = [t - x for x, t, _ in s]; res = [t - corr(x, p) for x, t, p in s]
    rms = lambda e: math.sqrt(sum(v * v for v in e) / len(e))
    print('%-12s error before: rms %.3f max %.3f ml/s | after: rms %.3f max %.3f' % (name, rms(raw), max(map(abs, raw)), rms(res), max(map(abs, res))))
if len(sys.argv) < 3:
    sys.exit(0)

from PIL import Image, ImageDraw, ImageFont
S=2; W,H=1100*S,640*S
im=Image.new('RGB',(W,H),'#ffffff'); d=ImageDraw.Draw(im)
F=lambda n,bold=False: ImageFont.truetype('C:/Windows/Fonts/'+('segoeuib.ttf' if bold else 'segoeui.ttf'),n*S)
TXT,SEC,GRID='#191919','#666666','#e6e6e6'
BLUE,ORANGE,AQUA='#257de0','#f47230','#00b894'
L,R,T,B=90*S,W-250*S,110*S,H-80*S
x0,x1,y0,y1=0.5,5.5,-0.30,0.30
X=lambda v:L+(v-x0)/(x1-x0)*(R-L); Y=lambda v:B-(v-y0)/(y1-y0)*(B-T)
d.text((L,24*S),"Flow In: error of the sensor against the real flow",font=F(22,True),fill=TXT)
d.text((L,58*S),"Error = flow read by In - flow weighed by the scale (ml/s). 2026-12-22, cold water, 25 s per point.",font=F(13),fill=SEC)
for i in range(-3,4):
    v=i/10; y=Y(v)
    d.line([(L,y),(R,y)],fill=GRID if i else '#191919',width=S if i else 2*S)
    t='%+.1f'%v if i else '0'; d.text((L-12*S,y),t,font=F(13),fill=SEC,anchor='rm')
for v in range(1,6):
    d.text((X(v),B+10*S),str(v),font=F(13),fill=SEC,anchor='ma'); d.line([(X(v),B),(X(v),B+5*S)],fill=SEC,width=S)
d.text(((L+R)/2,B+36*S),"Real flow (scale, g/s)",font=F(13),fill=SEC,anchor='ma')
d.text((L,T-22*S),"Error of In (ml/s)",font=F(13),fill=SEC)
# model lines: In reading for a true flow t at pressure p: In=(t-b-c*max(0,p-P0))/a
def model(p,col,lo,hi):
    pts=[]; t=lo
    while t<=hi+1e-9:
        e=(t-b-c*max(0,p-P0))/a-t; pts.append((X(t),Y(e))); t+=0.05
    d.line(pts,fill=col,width=2*S)
model(0,BLUE,1.3,5.1)
def dot(x,y,col):
    r=5*S; d.ellipse([x-r-2*S,y-r-2*S,x+r+2*S,y+r+2*S],fill='#ffffff'); d.ellipse([x-r,y-r,x+r,y+r],fill=col)
for x,t,p in opened: dot(X(t),Y(corr(x,p)-t),AQUA)
for x,t,p in closed: dot(X(t),Y(corr(x,p)-t),AQUA)
for x,t,p in opened: dot(X(t),Y(x-t),BLUE)
for x,t,p in closed: dot(X(t),Y(x-t),ORANGE)
# direct labels + legend
lx=R+24*S
def leg(y,col,t1,t2):
    dot(lx+6*S,y,col); d.text((lx+22*S,y-1*S),t1,font=F(13,True),fill=TXT,anchor='lm'); d.text((lx+22*S,y+19*S),t2,font=F(12),fill=SEC,anchor='lm')
leg(T+20*S,BLUE,"In as read, valve open","0 bar (%d points)" % len(opened))
leg(T+75*S,ORANGE,"In as read, valve closed","2.5 to 11.4 bar (%d points)" % len(closed))
leg(T+130*S,AQUA,"In corrected","the %d points" % len(pts))
d.text((lx,T+185*S),"Black line: the real flow",font=F(12),fill=SEC)
d.text((lx,T+205*S),"Blue curve: the correction",font=F(12),fill=SEC)
d.text((lx,T+225*S),"à 0 bar et à 10 bar",font=F(12),fill=SEC)
d.text((X(0.6),Y(0.27)),"In reads too much",font=F(12),fill=SEC); d.text((X(3.6),Y(-0.25)),"In reads too little",font=F(12),fill=SEC)
d.text((L,H-28*S),"Correction: real = %.3f × In + %.3f + %.4f × max(0, pressure - %.0f bar)"%(a,b,c,P0),font=F(12),fill=SEC)
im.save(sys.argv[2])
