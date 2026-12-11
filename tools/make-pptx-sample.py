#!/usr/bin/env python3
"""Fabrique samples/presentations/lyne-exemple.pptx, présentation d'essai de l'import PowerPoint.

Contenu entièrement original (textes de fiction, mire et vidéo synthétiques de samples/media) :
aucun texte biblique, aucun chant, aucune image protégée. Le fichier est écrit à la main en
OOXML (PresentationML), sans bibliothèque extérieure, pour couvrir ce que l'import doit traiter :
titres et sous-titres d'espaces réservés, puces, mise en forme mixte, couleurs du thème,
image, formes (rectangle, rectangle arrondi, ellipse), tableau, rotation, groupe, vidéo
intégrée, notes, fond uni et dégradé, transition en fondu, animation d'entrée.

    python3 -I tools/make-pptx-sample.py
"""
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "samples", "presentations", "lyne-exemple.pptx")
PNG = os.path.join(ROOT, "samples", "media", "lyne-mire.png")
MP4 = os.path.join(ROOT, "samples", "media", "lyne-mire-hevc-aac.mp4")

NS = ('xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" '
      'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" '
      'xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main"')
REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
PKG = "http://schemas.openxmlformats.org/package/2006/relationships"
HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
EMU = 914400          # par pouce
W, H = 12192000, 6858000   # 16:9, 13,333 × 7,5 pouces


def rels(entries):
    body = "".join(f'<Relationship Id="{rid}" Type="{REL}/{kind}" Target="{target}"{extra}/>'
                   for rid, kind, target, extra in entries)
    return HEAD + f'<Relationships xmlns="{PKG}">{body}</Relationships>'


def xfrm(x, y, w, h, rot=0):
    r = f' rot="{rot}"' if rot else ""
    return f'<a:xfrm{r}><a:off x="{x}" y="{y}"/><a:ext cx="{w}" cy="{h}"/></a:xfrm>'


def run(text, sz=None, b=False, i=False, color=None, scheme=None, font=None):
    attrs = ' lang="fr-FR"'
    if sz:
        attrs += f' sz="{sz}"'
    if b:
        attrs += ' b="1"'
    if i:
        attrs += ' i="1"'
    inner = ""
    if color:
        inner += f'<a:solidFill><a:srgbClr val="{color}"/></a:solidFill>'
    if scheme:
        inner += f'<a:solidFill><a:schemeClr val="{scheme}"/></a:solidFill>'
    if font:
        inner += f'<a:latin typeface="{font}"/>'
    return f'<a:r><a:rPr{attrs} dirty="0">{inner}</a:rPr><a:t>{text}</a:t></a:r>'


def para(runs, algn=None, bullet=False):
    ppr = ""
    if algn or bullet:
        inner = '<a:buFont typeface="Arial"/><a:buChar char="•"/>' if bullet else '<a:buNone/>'
        a = f' algn="{algn}"' if algn else ""
        ppr = f'<a:pPr marL="{342900 if bullet else 0}" indent="{-342900 if bullet else 0}"{a}>{inner}</a:pPr>'
    return f'<a:p>{ppr}{"".join(runs)}</a:p>'


def placeholder(sid, name, ph, paras, x=None):
    sppr = f'<p:spPr>{x}</p:spPr>' if x else '<p:spPr/>'
    return (f'<p:sp><p:nvSpPr><p:cNvPr id="{sid}" name="{name}"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr>'
            f'<p:nvPr>{ph}</p:nvPr></p:nvSpPr>{sppr}<p:txBody><a:bodyPr/><a:lstStyle/>{"".join(paras)}</p:txBody></p:sp>')


def shape(sid, name, geom, x, fill, paras=None, alpha=None, anchor="ctr"):
    a = f'<a:alpha val="{alpha}"/>' if alpha else ""
    body = (f'<p:txBody><a:bodyPr anchor="{anchor}"/><a:lstStyle/>{"".join(paras)}</p:txBody>' if paras
            else "")
    return (f'<p:sp><p:nvSpPr><p:cNvPr id="{sid}" name="{name}"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr>'
            f'<p:spPr>{x}<a:prstGeom prst="{geom}"><a:avLst/></a:prstGeom>'
            f'<a:solidFill><a:srgbClr val="{fill}">{a}</a:srgbClr></a:solidFill><a:ln><a:noFill/></a:ln></p:spPr>{body}</p:sp>')


def slide(tree, bg="", extra="", show=True):
    s = "" if show else ' show="0"'
    return (HEAD + f'<p:sld {NS}{s}><p:cSld>{bg}<p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>'
            f'<p:grpSpPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/><a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></p:grpSpPr>'
            f'{tree}</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>{extra}</p:sld>')


def notes(text, slide_number):
    return (HEAD + f'<p:notes {NS}><p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>'
            + placeholder(2, "Image de diapositive", '<p:ph type="sldImg"/>', [])
            + placeholder(3, "Notes", '<p:ph type="body" idx="1"/>', [para([run(text)])])
            + f'</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>')


THEME = HEAD + f'''<a:theme xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" name="Lyne Essai"><a:themeElements>
<a:clrScheme name="Lyne"><a:dk1><a:srgbClr val="111111"/></a:dk1><a:lt1><a:srgbClr val="FFFFFF"/></a:lt1>
<a:dk2><a:srgbClr val="1E3A5F"/></a:dk2><a:lt2><a:srgbClr val="EEF2F7"/></a:lt2>
<a:accent1><a:srgbClr val="F2A31B"/></a:accent1><a:accent2><a:srgbClr val="3D8BFD"/></a:accent2>
<a:accent3><a:srgbClr val="35C27A"/></a:accent3><a:accent4><a:srgbClr val="E8254F"/></a:accent4>
<a:accent5><a:srgbClr val="9B6DFF"/></a:accent5><a:accent6><a:srgbClr val="22B8CF"/></a:accent6>
<a:hlink><a:srgbClr val="3D8BFD"/></a:hlink><a:folHlink><a:srgbClr val="9B6DFF"/></a:folHlink></a:clrScheme>
<a:fontScheme name="Lyne"><a:majorFont><a:latin typeface="Helvetica Neue"/><a:ea typeface=""/><a:cs typeface=""/></a:majorFont>
<a:minorFont><a:latin typeface="Helvetica Neue"/><a:ea typeface=""/><a:cs typeface=""/></a:minorFont></a:fontScheme>
<a:fmtScheme name="Lyne"><a:fillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:fillStyleLst>
<a:lnStyleLst><a:ln w="9525"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln><a:ln w="25400"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln><a:ln w="38100"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln></a:lnStyleLst>
<a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst>
<a:bgFillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:bgFillStyleLst></a:fmtScheme>
</a:themeElements></a:theme>'''

MASTER = HEAD + f'''<p:sldMaster {NS}><p:cSld><p:bg><p:bgPr><a:solidFill><a:schemeClr val="bg2"/></a:solidFill><a:effectLst/></p:bgPr></p:bg><p:spTree>
<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>
{placeholder(2, "Titre", '<p:ph type="title"/>', [para([run("Titre du masque")])], xfrm(838200, 365125, 10515600, 1325563))}
{placeholder(3, "Texte", '<p:ph type="body" idx="1"/>', [para([run("Texte du masque")])], xfrm(838200, 1825625, 10515600, 4351338))}
</p:spTree></p:cSld>
<p:clrMap bg1="lt1" tx1="dk1" bg2="dk2" tx2="lt2" accent1="accent1" accent2="accent2" accent3="accent3" accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/>
<p:sldLayoutIdLst><p:sldLayoutId id="2147483649" r:id="rId1"/><p:sldLayoutId id="2147483650" r:id="rId2"/><p:sldLayoutId id="2147483651" r:id="rId3"/></p:sldLayoutIdLst>
<p:txStyles><p:titleStyle><a:lvl1pPr algn="l"><a:defRPr sz="4400" b="1"><a:solidFill><a:schemeClr val="tx2"/></a:solidFill><a:latin typeface="+mj-lt"/></a:defRPr></a:lvl1pPr></p:titleStyle>
<p:bodyStyle><a:lvl1pPr marL="228600" indent="-228600"><a:buFont typeface="Arial"/><a:buChar char="•"/><a:defRPr sz="2800"><a:solidFill><a:schemeClr val="tx2"/></a:solidFill><a:latin typeface="+mn-lt"/></a:defRPr></a:lvl1pPr></p:bodyStyle>
<p:otherStyle><a:lvl1pPr><a:defRPr sz="1800"><a:solidFill><a:schemeClr val="tx1"/></a:solidFill></a:defRPr></a:lvl1pPr></p:otherStyle></p:txStyles></p:sldMaster>'''


def layout(name, kind, tree):
    return (HEAD + f'<p:sldLayout {NS} type="{kind}" preserve="1"><p:cSld name="{name}"><p:spTree>'
            '<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>'
            f'{tree}</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>')


LAYOUT_TITLE = layout("Diapositive de titre", "title",
                      placeholder(2, "Titre", '<p:ph type="ctrTitle"/>', [], xfrm(1524000, 1122363, 9144000, 2387600))
                      + placeholder(3, "Sous-titre", '<p:ph type="subTitle" idx="1"/>', [], xfrm(1524000, 3602038, 9144000, 1655762)))
LAYOUT_CONTENT = layout("Titre et contenu", "obj",
                        placeholder(2, "Titre", '<p:ph type="title"/>', [])
                        + placeholder(3, "Contenu", '<p:ph idx="1"/>', []))
LAYOUT_BLANK = layout("Vide", "blank", "")

# --- Diapositives ----------------------------------------------------------------------------------
S1 = slide(
    placeholder(2, "Titre 1", '<p:ph type="ctrTitle"/>', [para([run("Bienvenue au culte d'essai", color="FFFFFF")], algn="ctr")])
    + placeholder(3, "Sous-titre 2", '<p:ph type="subTitle" idx="1"/>',
                  [para([run("Présentation d'exemple — contenu original", sz=2400, scheme="accent1")], algn="ctr")]),
    bg='<p:bg><p:bgPr><a:solidFill><a:srgbClr val="14213D"/></a:solidFill><a:effectLst/></p:bgPr></p:bg>')

S2 = slide(
    placeholder(2, "Titre 1", '<p:ph type="title"/>', [para([run("Annonces de la semaine")])])
    + placeholder(3, "Contenu 2", '<p:ph idx="1"/>',
                  [para([run("Repas partagé dimanche à "), run("midi", b=True)], bullet=True),
                   para([run("Répétition de la chorale "), run("jeudi soir", i=True)], bullet=True),
                   para([run("Inscriptions ouvertes", color="C0392B")], bullet=True)],
                  xfrm(838200, 1825625, 6400800, 4351338))
    + '<p:pic><p:nvPicPr><p:cNvPr id="4" name="Mire" descr="Mire de test synthétique"/><p:cNvPicPr><a:picLocks noChangeAspect="1"/></p:cNvPicPr><p:nvPr/></p:nvPicPr>'
      '<p:blipFill><a:blip r:embed="rId2"/><a:stretch><a:fillRect/></a:stretch></p:blipFill>'
      f'<p:spPr>{xfrm(7543800, 2057400, 3810000, 2143125)}<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>',
    extra='<p:transition spd="med"><p:fade/></p:transition>')

TABLE = ('<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="8" name="Tableau"/><p:cNvGraphicFramePr><a:graphicFrameLocks noGrp="1"/></p:cNvGraphicFramePr><p:nvPr/></p:nvGraphicFramePr>'
         f'<p:xfrm><a:off x="6705600" y="4114800" w="0"/><a:ext cx="4572000" cy="1371600"/></p:xfrm>'
         '<a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/table"><a:tbl><a:tblGrid><a:gridCol w="2286000"/><a:gridCol w="2286000"/></a:tblGrid>'
         '<a:tr h="685800"><a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:t>Jour</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc>'
         '<a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:t>Activité</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc></a:tr>'
         '<a:tr h="685800"><a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:t>Mardi</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc>'
         '<a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:t>Prière</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc></a:tr></a:tbl></a:graphicData></a:graphic></p:graphicFrame>')
TABLE = TABLE.replace(' w="0"', '')

GROUP = ('<p:grpSp><p:nvGrpSpPr><p:cNvPr id="9" name="Groupe"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>'
         '<p:grpSpPr><a:xfrm><a:off x="609600" y="4419600"/><a:ext cx="4572000" cy="1219200"/>'
         '<a:chOff x="0" y="0"/><a:chExt cx="9144000" cy="2438400"/></a:xfrm></p:grpSpPr>'
         + shape(10, "Groupe — fond", "rect", xfrm(0, 0, 9144000, 2438400), "1E3A5F")
         + '<p:sp><p:nvSpPr><p:cNvPr id="11" name="Groupe — texte"/><p:cNvSpPr txBox="1"/><p:nvPr/></p:nvSpPr>'
           f'<p:spPr>{xfrm(457200, 457200, 8229600, 1524000)}<a:prstGeom prst="rect"><a:avLst/></a:prstGeom><a:noFill/></p:spPr>'
           f'<p:txBody><a:bodyPr anchor="ctr"/><a:lstStyle/>{para([run("Texte dans un groupe", sz=2000, color="FFFFFF")], algn="ctr")}</p:txBody></p:sp>'
         '</p:grpSp>')

S3 = slide(
    shape(2, "Bandeau", "rect", xfrm(609600, 457200, 10972800, 1143000), "2E86AB", alpha="80000",
          paras=[para([run("Bandeau semi-transparent", sz=3200, b=True, color="FFFFFF")], algn="ctr")])
    + shape(3, "Carte", "roundRect", xfrm(609600, 1905000, 4572000, 2057400), "F18F01",
            paras=[para([run("Rectangle arrondi", sz=2400, color="14213D")], algn="ctr")])
    + shape(4, "Rond", "ellipse", xfrm(5791200, 1905000, 2057400, 2057400), "C73E1D")
    + shape(5, "Penché", "rect", xfrm(8382000, 1905000, 2743200, 1371600, rot=900000), "35C27A",
            paras=[para([run("Tourné de 15°", sz=2000)], algn="ctr")])
    + TABLE + GROUP,
    bg='<p:bg><p:bgPr><a:gradFill><a:gsLst><a:gs pos="0"><a:srgbClr val="0B132B"/></a:gs><a:gs pos="100000"><a:srgbClr val="3A506B"/></a:gs></a:gsLst><a:lin ang="5400000" scaled="0"/></a:gradFill><a:effectLst/></p:bgPr></p:bg>')

S4 = slide(
    placeholder(2, "Titre 1", '<p:ph type="title"/>', [para([run("Vidéo d'exemple")])])
    + '<p:pic><p:nvPicPr><p:cNvPr id="3" name="Vidéo"/><p:cNvPicPr><a:picLocks noChangeAspect="1"/></p:cNvPicPr>'
      '<p:nvPr><a:videoFile r:link="rId3"/><p:extLst><p:ext uri="{DAA4B4D4-6D71-4841-9C94-3DE7FCFB9230}">'
      '<p14:media xmlns:p14="http://schemas.microsoft.com/office/powerpoint/2010/main" r:embed="rId4"/></p:ext></p:extLst></p:nvPr></p:nvPicPr>'
      '<p:blipFill><a:blip r:embed="rId2"/><a:stretch><a:fillRect/></a:stretch></p:blipFill>'
      f'<p:spPr>{xfrm(2895600, 1828800, 6400800, 3600450)}<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>',
    extra=('<p:timing><p:tnLst><p:par><p:cTn id="1" dur="indefinite" restart="never" nodeType="tmRoot"><p:childTnLst>'
           '<p:seq concurrent="1" nextAc="seek"><p:cTn id="2" dur="indefinite" nodeType="mainSeq"><p:childTnLst>'
           '<p:par><p:cTn id="3" fill="hold"><p:stCondLst><p:cond delay="indefinite"/></p:stCondLst><p:childTnLst>'
           '<p:par><p:cTn id="4" presetID="10" presetClass="entr" presetSubtype="0" fill="hold" nodeType="clickEffect">'
           '<p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst><p:set><p:cBhvr><p:cTn id="5" dur="1" fill="hold"/>'
           '<p:tgtEl><p:spTgt spid="2"/></p:tgtEl><p:attrNameLst><p:attrName>style.visibility</p:attrName></p:attrNameLst></p:cBhvr>'
           '<p:to><p:strVal val="visible"/></p:to></p:set></p:childTnLst></p:cTn></p:par>'
           '</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn><p:prevCondLst><p:cond evt="onPrev" delay="0"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:prevCondLst>'
           '<p:nextCondLst><p:cond evt="onNext" delay="0"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:nextCondLst></p:seq>'
           '</p:childTnLst></p:cTn></p:par></p:tnLst></p:timing>'))

NOTES_MASTER = (HEAD + f'<p:notesMaster {NS}><p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>'
                + placeholder(2, "Notes", '<p:ph type="body" idx="1"/>', [])
                + '</p:spTree></p:cSld><p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" accent3="accent3" '
                'accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/></p:notesMaster>')

PRESENTATION = (HEAD + f'<p:presentation {NS} saveSubsetFonts="1">'
                '<p:sldMasterIdLst><p:sldMasterId id="2147483648" r:id="rId1"/></p:sldMasterIdLst>'
                '<p:notesMasterIdLst><p:notesMasterId r:id="rId2"/></p:notesMasterIdLst>'
                '<p:sldIdLst><p:sldId id="256" r:id="rId3"/><p:sldId id="257" r:id="rId4"/><p:sldId id="258" r:id="rId5"/><p:sldId id="259" r:id="rId6"/></p:sldIdLst>'
                f'<p:sldSz cx="{W}" cy="{H}"/><p:notesSz cx="6858000" cy="9144000"/></p:presentation>')

CT = (HEAD + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
      '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
      '<Default Extension="xml" ContentType="application/xml"/><Default Extension="png" ContentType="image/png"/>'
      '<Default Extension="mp4" ContentType="video/mp4"/>'
      '<Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/>'
      '<Override PartName="/ppt/slideMasters/slideMaster1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml"/>'
      + "".join(f'<Override PartName="/ppt/slideLayouts/slideLayout{n}.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml"/>' for n in (1, 2, 3))
      + "".join(f'<Override PartName="/ppt/slides/slide{n}.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/>' for n in (1, 2, 3, 4))
      + "".join(f'<Override PartName="/ppt/notesSlides/notesSlide{n}.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.notesSlide+xml"/>' for n in (1, 4))
      + '<Override PartName="/ppt/notesMasters/notesMaster1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.notesMaster+xml"/>'
      '<Override PartName="/ppt/theme/theme1.xml" ContentType="application/vnd.openxmlformats-officedocument.theme+xml"/>'
      '<Override PartName="/ppt/theme/theme2.xml" ContentType="application/vnd.openxmlformats-officedocument.theme+xml"/>'
      '<Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml"/>'
      '<Override PartName="/docProps/app.xml" ContentType="application/vnd.openxmlformats-officedocument.extended-properties+xml"/></Types>')

CORE = (HEAD + '<cp:coreProperties xmlns:cp="http://schemas.openxmlformats.org/package/2006/metadata/core-properties" '
        'xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:dcterms="http://purl.org/dc/terms/" '
        'xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"><dc:title>Présentation d\'exemple Lyne</dc:title>'
        '<dc:creator>Lyne Presenter (fichier d\'essai)</dc:creator></cp:coreProperties>')
APP = (HEAD + '<Properties xmlns="http://schemas.openxmlformats.org/officeDocument/2006/extended-properties">'
       '<Application>Lyne Presenter — fichier d\'essai</Application><Slides>4</Slides></Properties>')


def main():
    for path in (PNG, MP4):
        if not os.path.exists(path):
            sys.exit(f"Échantillon absent : {path} (lancer tools/make-samples.sh)")
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", CT)
        z.writestr("_rels/.rels", rels([("rId1", "officeDocument", "ppt/presentation.xml", ""),
                                        ("rId2", "metadata/core-properties", "docProps/core.xml", ""),
                                        ("rId3", "extended-properties", "docProps/app.xml", "")])
                   .replace(f"{REL}/metadata/core-properties", "http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties"))
        z.writestr("docProps/core.xml", CORE)
        z.writestr("docProps/app.xml", APP)
        z.writestr("ppt/presentation.xml", PRESENTATION)
        z.writestr("ppt/_rels/presentation.xml.rels", rels(
            [("rId1", "slideMaster", "slideMasters/slideMaster1.xml", ""), ("rId2", "notesMaster", "notesMasters/notesMaster1.xml", "")]
            + [(f"rId{n + 2}", "slide", f"slides/slide{n}.xml", "") for n in (1, 2, 3, 4)]
            + [("rId7", "theme", "theme/theme1.xml", "")]))
        z.writestr("ppt/theme/theme1.xml", THEME)
        z.writestr("ppt/theme/theme2.xml", THEME)
        z.writestr("ppt/slideMasters/slideMaster1.xml", MASTER)
        z.writestr("ppt/slideMasters/_rels/slideMaster1.xml.rels", rels(
            [(f"rId{n}", "slideLayout", f"../slideLayouts/slideLayout{n}.xml", "") for n in (1, 2, 3)]
            + [("rId4", "theme", "../theme/theme1.xml", "")]))
        for n, body in ((1, LAYOUT_TITLE), (2, LAYOUT_CONTENT), (3, LAYOUT_BLANK)):
            z.writestr(f"ppt/slideLayouts/slideLayout{n}.xml", body)
            z.writestr(f"ppt/slideLayouts/_rels/slideLayout{n}.xml.rels", rels([("rId1", "slideMaster", "../slideMasters/slideMaster1.xml", "")]))
        z.writestr("ppt/notesMasters/notesMaster1.xml", NOTES_MASTER)
        z.writestr("ppt/notesMasters/_rels/notesMaster1.xml.rels", rels([("rId1", "theme", "../theme/theme2.xml", "")]))
        z.writestr("ppt/slides/slide1.xml", S1)
        z.writestr("ppt/slides/_rels/slide1.xml.rels", rels([("rId1", "slideLayout", "../slideLayouts/slideLayout1.xml", ""),
                                                            ("rId2", "notesSlide", "../notesSlides/notesSlide1.xml", "")]))
        z.writestr("ppt/slides/slide2.xml", S2)
        z.writestr("ppt/slides/_rels/slide2.xml.rels", rels([("rId1", "slideLayout", "../slideLayouts/slideLayout2.xml", ""),
                                                            ("rId2", "image", "../media/image1.png", "")]))
        z.writestr("ppt/slides/slide3.xml", S3)
        z.writestr("ppt/slides/_rels/slide3.xml.rels", rels([("rId1", "slideLayout", "../slideLayouts/slideLayout3.xml", "")]))
        z.writestr("ppt/slides/slide4.xml", S4)
        z.writestr("ppt/slides/_rels/slide4.xml.rels", rels(
            [("rId1", "slideLayout", "../slideLayouts/slideLayout2.xml", ""), ("rId2", "image", "../media/image1.png", ""),
             ("rId3", "video", "../media/media1.mp4", ""), ("rId5", "notesSlide", "../notesSlides/notesSlide4.xml", "")])
            .replace('</Relationships>', '<Relationship Id="rId4" Type="http://schemas.microsoft.com/office/2007/relationships/media" '
                                         'Target="../media/media1.mp4"/></Relationships>'))
        for n, text in ((1, "Accueillir l'assemblée, puis annoncer le premier chant."), (4, "Lancer la vidéo, puis reprendre la parole à la fin.")):
            z.writestr(f"ppt/notesSlides/notesSlide{n}.xml", notes(text, n))
            z.writestr(f"ppt/notesSlides/_rels/notesSlide{n}.xml.rels", rels(
                [("rId1", "notesMaster", "../notesMasters/notesMaster1.xml", ""), ("rId2", "slide", f"../slides/slide{n}.xml", "")]))
        z.write(PNG, "ppt/media/image1.png")
        z.write(MP4, "ppt/media/media1.mp4")
    print(f"Écrit : {OUT} ({os.path.getsize(OUT)} octets)")


if __name__ == "__main__":
    main()
