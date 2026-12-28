#include "map/layout.h"
#include "analysis/raster.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/output.h"
#include <QPainter>
#include <QPdfWriter>
#include <QPageSize>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <gdal_priv.h>
#include <cmath>

namespace mygis {
namespace {
struct Key {
    QColor color;
    QString text;
    int kind=0;
    QVector<QColor> ramp;
};
struct Page {
    QSize units;
    QSize pixels;
    QRect map;
    QRect legend;
    Frame drawn;
    QVector<Key> entries;
    QString crs;
};
QVector<Key> keys(const Project& project) {
    QVector<Key> result;
    for(const auto& l:project.layers) {
        if(!l.visible || l.opacity<=0)continue;
        auto type=wkbFlatten(l.data.geometryType);
        int kind=l.raster?3:(type==wkbPoint||type==wkbMultiPoint)?1:(type==wkbLineString||type==wkbMultiLineString)?2:0;
        if(kind==1 && l.symbol.pointSize<=0 && l.symbol.labelField>=0)continue;
        if(l.raster){
            auto symbol=rasterLegend(l.image,l.rasterStyle);
            result<<Key{{},l.name,-1};
            if(!symbol.caption.isEmpty())result<<Key{{},symbol.caption,symbol.ramp.isEmpty()?-2:3,symbol.ramp};
            for(const auto& item:symbol.items)result<<Key{item.second,item.first,0};
            continue;
        }
        if(l.symbol.palette.isEmpty()||l.symbol.classifyField<0)result<<Key{l.symbol.color,l.name,kind};
        else {
            result<<Key{{},l.name,-1};
            for(int i=0;i<l.symbol.palette.size();++i)result<<Key{l.symbol.palette[i],legendCaption(l,i),kind};
        }
    }
    return result;
}
Page prepare(const Project& scene,const Layout& opt,int edge) {
    if(edge<180 || edge>7200)problem("地图输出尺寸无效。");
    if(std::none_of(scene.layers.cbegin(),scene.layers.cend(),[](const Layer& l){return l.visible && l.opacity>0;}))
        problem("请先显示要输出的图层。");
    Page p;
    if(opt.plain) {
        const double ratio=scene.view.isValid()?scene.view.width()/scene.view.height():1;
        p.units=ratio>1?QSize(1200,qMax(1,qRound(1200/ratio))):QSize(qMax(1,qRound(1200*ratio)),1200);
        p.pixels=ratio>1?QSize(edge,qMax(1,qRound(edge/ratio))):QSize(qMax(1,qRound(edge*ratio)),edge);
        p.map=QRect(QPoint(),p.units);
    } else {
        p.units=opt.portrait?QSize(849,1200):QSize(1200,849);
        p.pixels=p.units.scaled(edge,edge,Qt::KeepAspectRatio);
        p.map=QRect(43,102,p.units.width()-86,p.units.height()-172);
        if(opt.legend) {
            p.entries=keys(scene);
            if(opt.portrait) {
                p.map.adjust(0,0,0,-208);
                p.legend=QRect(43,p.map.bottom()+18,p.map.width(),192);
            } else {
                p.map.adjust(0,0,-239,0);
                p.legend=QRect(p.map.right()+20,102,220,p.map.height());
            }
        }
    }
    double scale=edge/1200.;
    QSize target=opt.plain?p.pixels:p.map.size()*scale;
    p.drawn=render(scene,{target,scale,QColor("#f3f4ee"),opt.selected,opt.labels});
    if(p.drawn.image.isNull() || !p.drawn.errors.isEmpty())problem("部分内容绘制失败。\n"+p.drawn.errors.join("\n"));
    p.crs=scene.crs.isEmpty()?"未定义坐标系":crsId(scene.crs);
    return p;
}
void drawLegend(QPainter& pen,const Page& page,const Layout& opt,const QColor& accent) {
    auto area=page.legend;
    pen.fillRect(area,QColor("#f4f7f6"));
    pen.save();pen.translate(area.topLeft());
    auto font=pen.font();
    font.setPixelSize(16);font.setBold(true);pen.setFont(font);pen.setPen(accent);
    pen.drawText(17,28,"图例");
    int columns=opt.portrait?3:1;
    int available=area.height();
    if(!opt.annotation.trimmed().isEmpty()) {
        font.setPixelSize(13);font.setBold(false);pen.setFont(font);
        QRect note=opt.portrait?QRect(area.width()*2/3+10,14,area.width()/3-22,area.height()-20):
                               QRect(15,area.height()-178,area.width()-30,168);
        if(opt.portrait)columns=2;
        else available=note.top()-10;
        pen.setPen(QPen(QColor("#c8dbd6"),1));pen.drawLine(note.topLeft(),note.topRight());
        font.setPixelSize(14);font.setBold(true);pen.setFont(font);pen.setPen(accent);
        pen.drawText(note.adjusted(1,11,0,-2),Qt::AlignLeft|Qt::AlignTop,"地图说明");
        font.setPixelSize(13);font.setBold(false);pen.setFont(font);pen.setPen(QColor("#435b60"));
        pen.drawText(note.adjusted(1,39,0,-2),Qt::AlignTop|Qt::AlignLeft|Qt::TextWrapAnywhere,opt.annotation.trimmed());
    }
    int capacity=(available-47)/22;
    int rows=std::max(1,qMin(capacity,int(page.entries.size()+columns-1)/columns));
    int spacing=std::min(31,(available-48)/rows);
    int colWidth=(area.width()-20)/(opt.portrait?3:1);
    int max=columns*capacity;
    for(int i=0;i<page.entries.size()&&i<max;++i) {
        const auto& entry=page.entries.at(i);
        double x=16+(i/rows)*colWidth,y=49+(i%rows)*spacing;
        if(i==max-1&&page.entries.size()>max) {
            pen.setPen(QColor("#5b6b70"));
            pen.drawText(QPointF(x,y+4),QString("另有 %1 项").arg(page.entries.size()-max+1));break;
        }
        font.setPixelSize(13);font.setBold(entry.kind==-1);pen.setFont(font);
        pen.setPen(Qt::NoPen);pen.setBrush(entry.color);
        if(entry.kind==1)pen.drawEllipse(QPointF(x+10,y),5,5);
        else if(entry.kind==2) {
            pen.setPen(QPen(entry.color,3,Qt::SolidLine,Qt::RoundCap));pen.drawLine(QPointF(x,y+3),QPointF(x+20,y-3));
        } else if(entry.kind==3) {
            if(entry.ramp.size()==3) {
                for(int k=0;k<3;++k)pen.fillRect(QRectF(x+k*7,y-5,7,11),entry.ramp.at(k));
            }else if(entry.ramp.size()>=2){
                QLinearGradient ramp(x,y,x+33,y);
                for(int k=0;k<entry.ramp.size();++k)ramp.setColorAt(k/double(entry.ramp.size()-1),entry.ramp[k]);
                pen.fillRect(QRectF(x,y-5,33,11),ramp);
            }
        }else if(entry.kind==0) {
            pen.setPen(QPen(entry.color.darker(110),1.));pen.drawRoundedRect(QRectF(x,y-5,21,11),1.5,1.5);
        }
        pen.setPen(QColor("#2c4147"));
        int margin=entry.kind<0?0:entry.kind==3&&entry.ramp.size()>3?39:31;
        pen.drawText(QRectF(x+margin,y-10,colWidth-8-margin,20),Qt::AlignLeft|Qt::AlignVCenter,
                     pen.fontMetrics().elidedText(entry.text,Qt::ElideRight,colWidth-12-margin));
    }
    pen.restore();
}
void paintPage(QPainter& pen,const Page& page,const Layout& opt,QSize pixels) {
    if(opt.plain) {pen.drawImage(QRect(QPoint(),pixels),page.drawn.image);return;}
    const auto& m=page.map;
    auto w=page.units.width(),h=page.units.height();
    auto accent=opt.theme==1?QColor("#284e80"):opt.theme==2?QColor("#87382c"):QColor("#0a7165");
    auto ink=QColor("#213e46");
    pen.save();
    pen.scale(pixels.width()/double(w),pixels.height()/double(h));
    pen.setRenderHint(QPainter::Antialiasing,true);pen.setRenderHint(QPainter::SmoothPixmapTransform);
    pen.fillRect(QRect(QPoint(),page.units),Qt::white);
    pen.fillRect(43,32,6,44,accent);
    QFont font("Microsoft YaHei UI");font.setPixelSize(30);font.setBold(true);pen.setFont(font);pen.setPen(ink);
    auto title=opt.title.trimmed();
    if(title.isEmpty())title="专题地图";
    pen.drawText(QRect(65,27,w-111,53),Qt::AlignLeft|Qt::AlignVCenter,pen.fontMetrics().elidedText(title,Qt::ElideRight,w-112));
    pen.drawImage(m,page.drawn.image);
    pen.setBrush(Qt::NoBrush);pen.setPen(QPen(QColor("#c9d6d6"),1));pen.drawRect(m);
    if(opt.legend)drawLegend(pen,page,opt,accent);
    if(opt.coordinates) {
        auto view=page.drawn.view;
        font.setPixelSize(11);font.setBold(false);pen.setFont(font);pen.setPen(QColor("#63747a"));
        for(int k=0;k<=4;++k) {
            auto x=m.left()+k*m.width()/4.;
            auto label=QString::number(view.left()+k*view.width()/4.,'f',view.width()<200?4:0);
            pen.drawText(QRectF(k==0?x:x-42,84,84,16),(k==0?Qt::AlignLeft:Qt::AlignHCenter)|Qt::AlignVCenter,label);
            pen.drawLine(QPointF(x,102),QPointF(x,107));
            auto y=m.top()+k*m.height()/4.;
            auto value=QString::number(view.bottom()-k*view.height()/4.,'f',view.height()<200?4:0);
            pen.drawLine(QPointF(43,y),QPointF(48,y));
            pen.save();pen.translate(37,y);pen.rotate(-90);pen.drawText(QRectF(k==0?-90:k==4?0:-45,-16,90,16),
                (k==0?Qt::AlignRight:k==4?Qt::AlignLeft:Qt::AlignHCenter)|Qt::AlignVCenter,value);pen.restore();
        }
    }
    if(opt.north && page.drawn.trueNorth) {
        pen.save();pen.translate(m.right()-43,m.top()+44);
        pen.setPen(Qt::NoPen);pen.setBrush(QColor(255,255,255,224));pen.drawEllipse(QPointF(0,0),34,34);
        const auto angle=*page.drawn.trueNorth;
        pen.rotate(angle);
        font.setPixelSize(14);font.setBold(true);pen.setFont(font);pen.setPen(ink);
        pen.save();pen.translate(0,-22);pen.rotate(-angle);
        pen.drawText(QRect(-15,-10,30,20),Qt::AlignCenter,"N");
        pen.restore();
        pen.setBrush(ink);pen.drawPolygon(QPolygonF{{0,-12},{12,21},{0,13},{-12,21}});
        pen.setPen(Qt::NoPen);pen.setBrush(Qt::white);pen.drawPolygon(QPolygonF{{0,-7},{9,17},{0,12}});
        pen.restore();
    }
    if(opt.scale && page.drawn.metersPerPixel>0) {
        auto step=page.drawn.metersPerPixel*page.drawn.image.width()/m.width();
        auto power=std::pow(10.,std::floor(std::log10(step*165)));
        auto ratio=step*165/power;
        auto units=power*(ratio<2?1:ratio<5?2:5);
        double length=units/step;
        pen.save();pen.translate(m.left()+29,m.bottom()-29);
        font.setPixelSize(12);font.setWeight(QFont::DemiBold);pen.setFont(font);
        pen.setPen(Qt::NoPen);pen.setBrush(QColor(255,255,255,228));pen.drawRoundedRect(QRectF(-12,-24,qMax(82.,length)+25,43),4,4);
        pen.setPen(ink);pen.drawText(QRectF(0,-22,qMax(82.,length)+5,18),Qt::AlignLeft,readableDistance(units));
        for(int i=0;i<4;++i) {
            pen.setBrush(i%2?Qt::white:ink);pen.drawRect(QRectF(i*length/4.,1,length/4.,6));
        }
        pen.restore();
    }
    font.setBold(false);font.setPixelSize(13);pen.setFont(font);pen.setPen(QColor("#53686c"));
    pen.drawText(QRect(43,h-50,w-364,22),Qt::AlignLeft|Qt::AlignVCenter,
                 pen.fontMetrics().elidedText(opt.byline,Qt::ElideRight,w-370));
    pen.drawText(QRect(w-339,h-50,296,22),Qt::AlignRight|Qt::AlignVCenter,pen.fontMetrics().elidedText(page.crs,Qt::ElideLeft,294));
    pen.restore();
}
QImage compose(const Page& page,const Layout& opt) {
    if(opt.plain)return page.drawn.image.convertToFormat(QImage::Format_RGB888);
    QImage result(page.pixels,QImage::Format_RGB32);
    if(result.isNull())problem("输出地图过大，请降低分辨率。");
    QPainter pen(&result);paintPage(pen,page,opt,page.pixels);pen.end();
    return result;
}
void world(const QString& path,const Page& page,const QString& crs) {
    const auto& r=page.drawn.view;
    auto width=r.width()/page.pixels.width(),height=r.height()/page.pixels.height();
    auto base=QFileInfo(path).dir().absoluteFilePath(QFileInfo(path).completeBaseName());
    auto write=[&](const QString& suffix,const QByteArray& bytes) {
        QFile file(base+suffix);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush())problem("坐标文件写入失败。");
    };
    QByteArray lines;
    for(double val:{width,0.,0.,-height,r.left()+width/2,r.bottom()-height/2})
        lines+=QByteArray::number(val,'g',17)+"\n";
    write(".pgw",lines);
    if(!crs.isEmpty()) {
        auto sr=parseCrs(crs);sr.morphToESRI();
        write(".prj",asWkt(sr).toUtf8());
    }
}
void geotiff(const QString& path,const Page& page,const QString& crs) {
    const auto& r=page.drawn.view;
    auto size=page.pixels;
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if(!driver)problem("缺少 GeoTIFF 支持。");
    const char* options[]={"COMPRESS=DEFLATE","TILED=YES",nullptr};
    std::unique_ptr<GDALDataset> ds(driver->Create(path.toUtf8(),size.width(),size.height(),3,GDT_Byte,options));
    if(!ds)problem("GeoTIFF 创建失败。",true);
    double affine[]={r.left(),r.width()/size.width(),0.,r.bottom(),0.,-r.height()/size.height()};
    if(ds->SetGeoTransform(affine)!=CE_None || ds->SetProjection(crs.toUtf8())!=CE_None)
        problem("写入空间参考失败。",true);
    auto image=page.drawn.image.convertToFormat(QImage::Format_RGB888);
    if(image.isNull() || ds->RasterIO(GF_Write,0,0,size.width(),size.height(),image.bits(),size.width(),size.height(),
            GDT_Byte,3,nullptr,3,image.bytesPerLine(),1,nullptr)!=CE_None || ds->Close()!=CE_None)
        problem("地图影像写入失败。",true);
}
}
QImage layoutPreview(const Project& scene,const Layout& opt,int edge) {
    return compose(prepare(scene,opt,edge),opt);
}
QStringList writeLayout(const Project& scene,const Layout& opt,const QString& target) {
    QString suffix=QFileInfo(target).suffix().toLower();
    if(suffix!="png" && !(suffix=="pdf"&&!opt.plain) && !(opt.plain&&(suffix=="tif"||suffix=="tiff")))
        problem("请检查保存格式。排版地图可以保存为 PDF 或 PNG，纯地图可以保存为 GeoTIFF 或 PNG。");
    if(opt.dpi<72 || opt.dpi>600)problem("输出分辨率需在 72 与 600 dpi 之间。");
    if(opt.plain && scene.crs.isEmpty())problem("请先定义地图坐标系，再导出带地理定位的地图。");
    NewDataset output(target);
    auto page=prepare(scene,opt,qRound(opt.dpi*297./25.4));
    progress(.8,"写入地图文件");
    if(suffix=="pdf") {
        QFile device(output.path());
        if(!device.open(QIODevice::WriteOnly))problem("创建 PDF 失败。");
        {
            QPdfWriter pdf(&device);pdf.setTitle(opt.title);pdf.setCreator("MYGIS 2.0");
            pdf.setResolution(opt.dpi);
            pdf.setPageSize(QPageSize(QPageSize::A4));
            pdf.setPageOrientation(opt.portrait?QPageLayout::Portrait:QPageLayout::Landscape);
            pdf.setPageMargins(QMarginsF{},QPageLayout::Millimeter);
            QPainter pen(&pdf);
            if(!pen.isActive())problem("PDF 画布初始化失败。");
            paintPage(pen,page,opt,{pdf.width(),pdf.height()});
            if(!pen.end())problem("PDF 渲染失败。");
        }
        if(!device.flush()||device.error()!=QFile::NoError)problem("PDF 保存失败。");
        device.close();
    }else if(suffix=="png") {
        auto image=compose(page,opt);
        image.setDotsPerMeterX(qRound(opt.dpi/.0254));image.setDotsPerMeterY(qRound(opt.dpi/.0254));
        QImageWriter writer(output.path(),"png");
        if(!writer.write(image))problem("地图写入失败。"+writer.errorString());
        if(opt.plain)world(output.path(),page,scene.crs);
    }else geotiff(output.path(),page,scene.crs);
    return output.commit();
}
}
