from reportlab.pdfgen.canvas import Canvas
from reportlab.pdfbase import pdfmetrics as fm
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.colors import HexColor
from reportlab.lib.pagesizes import A4
from reportlab.platypus import Paragraph
from reportlab.lib.styles import ParagraphStyle
from html import escape
from pathlib import Path
from pypdf import PdfReader
import re,sys
for k,f in [('Cal','calibri'),('Bold','calibrib'),('Mono','consola')]:
 fm.registerFont(TTFont(k,'C:/Windows/Fonts/'+f+'.ttf'))
fm.registerFontFamily('Cal',normal='Cal',bold='Bold',italic='Cal',boldItalic='Bold')
W,H=A4
L=38; R=W-L; B=R-L
dark='#102F43'; teal='#006D69'; ink='#193447'; muted='#466070'; pale='#E4F4F0'; paper='#F0F5F7'; rule='#C5D6DC'; rust='#A33B19'; white='#FFFFFF'
def box(x,y,w,h,fill):
 c.setFillColor(HexColor(fill));c.rect(x,H-y-h,w,h,stroke=0,fill=1)
def line(a,b,x,y,color=rule,width=.65):
 c.setStrokeColor(HexColor(color));c.setLineWidth(width);c.line(a,H-b,x,H-y)
def label(x,y,s,size=10,font='Bold',color=dark,align='l'):
 c.setFillColor(HexColor(color));c.setFont(font,size)
 fn={'l':c.drawString,'r':c.drawRightString,'c':c.drawCentredString}[align];fn(x,H-y,s)
def node(x,y):
 c.setFillColor(HexColor(teal));c.circle(x,H-y,2.4,stroke=0,fill=1)
def layout(s,w,z,weight='Cal',col=ink,ld=1.215):
 s=escape(s)
 s=re.sub(r'\*\*(.*?)\*\*',r'<b>\1</b>',s)
 s=re.sub(chr(96)+r'(.*?)'+chr(96),r'<font name="Mono" size="'+str(round(z*.9,2))+r'">\1</font>',s)
 s=re.sub(r'\[([^\]]+)\]\((https?://[^)]+)\)',r'<a href="\2" color="#006763"><u>\1</u></a>',s)
 p=Paragraph(s,ParagraphStyle('p',fontName=weight,fontSize=z,leading=z*ld,textColor=HexColor(col),allowWidows=1,splitLongWords=1))
 return p,p.wrap(w,1000)[1]
def at(p,x,t,h):p.drawOn(c,x,H-t-h)
def kelvin(y):
 box(L,y,B,94,paper)
 cx=W/2
 line(L+24,y+31,R-24,y+31,dark,5)
 box(cx-61,y+17,122,28,dark)
 for x in [cx-75,cx+61]:box(x,y+17,14,28,'#B78344')
 label(cx,y+35,'R010    /    10 mΩ',11,'Bold',white,'c')
 label(L+23,y+19,'EINGANG',8,'Bold',muted);label(R-23,y+19,'ZUR LAST',8,'Bold',muted,'r')
 for sign,d in [('+',-1),('-',1)]:
  x=cx+d*64
  line(x,y+41,x,y+76,teal,1.7);line(x,y+76,cx+28*d,y+76,teal,1.7)
  node(x,y+41);node(x,y+62)
  label(x+12*d,y+65,'TP '+sign,10,'Mono',teal,'r' if d==-1 else 'l')
 box(cx-29,y+64,58,22,teal);label(cx,y+79,'INA',11,'Bold',white,'c')
 label(L+23,y+82,'Lastpfad',9,'Bold',dark);label(R-23,y+82,'Kelvin-Paar',9,'Bold',teal,'r')
def power(y):
 box(L,y,B,88,paper)
 a=L+10
 line(a+13,y+20,R-30,y+20,dark,2)
 line(a+232,y+20,a+232,y+69,teal,1.5);node(a+232,y+20)
 for h in [44,69]:line(a+232,y+h,a+310,y+h,teal,1.5)
 node(a+232,y+44)
 for x,h,w,t in [(0,20,43,'J4'),(54,20,101,'Eingangsschutz'),(166,20,45,'R24'),(263,20,50,'R27'),(325,20,101,'Endstufe'),(440,20,58,'J2'),(263,44,235,'Logikregler  /  MCU und Schnittstellen'),(263,69,235,'Geschützter Abgang  /  V_RX_OUT an J5')]:
  box(a+x,y+h-10,w,20,dark if h==20 else teal)
  label(a+x+w/2,y+h+3.5,t,9.7,'Bold',white,'c')
 label(a+5,y+55,'Gesamtstrom über R24',10,'Bold',ink)
 label(a+5,y+69,'Bahnspeisung zusätzlich über R27',9.4,'Cal',muted)
def content(z,space,draw):
 y=106 if short else 103
 for j,block in enumerate(blocks):
  if block.startswith('# '):continue
  if block.startswith('## '):
   if not short:continue
   n,title=block[3:].split(' / ',1)
   if draw:
    label(L,y+11,n,11.8,'Mono',teal);label(L+26,y+11,title,13.4,'Bold',dark)
   y+=16
   continue
  if block.startswith('### '):
   if draw:label(L,y+12,block[4:],14.6,'Bold',dark)
   y+=17.5+space*.22
   continue
  if block.startswith('> '):
   p,h=layout(block[2:],B-25,z+.15,'Bold',dark,1.16)
   if draw:
    box(L,y,B,h+16,pale);box(L,y,3,h+16,teal);at(p,L+13,y+7,h)
   y+=h+16+space
   continue
  if block.startswith('|'):
   rows=[a[1:-1].strip().split(' | ') for a in block.splitlines() if not a.startswith('| ---')]
   sizes={1:[.225,.775],2:[.27,.73],3:[.265,.145,.145,.445],4:[.21,.275,.29,.225],5:[.24,.76],6:[.09,.295,.615],7:[.247,.753],8:[.259,.741]}[number]
   for i,row in enumerate(rows):
    assert len(row)==len(sizes),row
    cells=[layout(s.strip(),w*B-16,z-.35,'Bold' if not i or not k else 'Cal',white if not i else dark,1.15) for k,(s,w) in enumerate(zip(row,sizes))]
    ht=max(h for p,h in cells)+9
    if draw:
     box(L,y,B,ht,dark if not i else (paper if i%2 else '#F9FBFC'))
     x=L
     for k,((p,h),w) in enumerate(zip(cells,sizes)):
      if k:line(x,y,x,y+ht,'#416075' if not i else rule,.45)
      at(p,x+8,y+3.8,h);x+=w*B
     line(L,y+ht,R,y+ht,rule,.5)
    y+=ht
   y+=space
   continue
  if block.startswith(chr(96)*3):
   if draw:(kelvin if number==4 else power)(y)
   y+=(94 if number==4 else 88)+space
   continue
  if block.startswith('1. '):
   for i,a in enumerate(block.splitlines()):
    p,h=layout(a.split('. ',1)[1],B-27,z)
    if draw:
     label(L,y+10,'0'+str(i+1),10,'Mono',teal);at(p,L+27,y,h)
    y+=h+space*.7
   continue
  offset=26 if short else 0
  p,h=layout(block,B-offset,z,ld=1.16 if short else 1.22)
  if draw:at(p,L+offset,y,h)
  y+=h+space
 return y-space
for file in sorted(Path('docs/controlunit').glob('ControlUnit-V2-*.md')):
 short='TLDR' in file.name
 out=Path('output/pdf')/(file.stem+'.pdf')
 c=Canvas(str(out),pagesize=A4,pageCompression=1)
 c.setTitle('ControlUnit V2 | '+('PCB-Briefing' if short else 'Änderungen an Schaltung und Layout'))
 c.setAuthor('ControlUnit | Hardwareentwicklung')
 src=file.read_text(encoding='utf-8')
 pages=[src] if short else re.split(r'\n\n(?=## \d\d / )',src)[1:]
 for number,page in enumerate(pages,1):
  blocks=page.strip().split('\n\n')
  title='PCB-Briefing' if short else blocks[0].split(' / ',1)[1]
  box(0,0,W,5,teal)
  for i in range(4):box(L,23+i*4,24-(i%2)*6,2.6,teal if i%2==0 else dark)
  label(L+33,34,'CONTROLUNIT   /   V2',11.4,'Bold',dark)
  label(R,34,'PCB   /   TLDR' if short else 'HARDWARE   /   ÄNDERUNGEN      '+str(number).zfill(2),10,'Bold',teal,'r')
  line(L,46,R,46)
  label(L,82,title,25.5,'Bold',dark)
  assert fm.stringWidth(title,'Bold',25.5)<B
  line(L,805,R,805)
  label(L,821,'ENTWURF     /     15.12.2026',9.2,'Bold',muted)
  label(R,821,'CONTROLUNIT V2      /      '+str(number)+'  von  '+str(len(pages)),9.2,'Bold',muted,'r')
  z=11.2 if short else 12.1
  spacing=8.5
  while content(z,spacing,False)>787:
   z-=.1
   assert z>8.5
  while spacing<16 and content(z,spacing+.25,False)<788:spacing+=.25
  print(file.name,number,round(z,2),spacing,round(content(z,spacing,True),1))
  c.showPage()
 c.save()
 reader=PdfReader(str(out))
 assert len(reader.pages)==len(pages)
 for i,p in enumerate(reader.pages):
  text=p.extract_text()
  assert 'CONTROLUNIT' in text and 'ENTWURF' in text and '�' not in text and len(text)>1200
 print('links',sum(len(p.get('/Annots',[])) for p in reader.pages))
