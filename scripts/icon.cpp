// Convert the project's SVG mark to Windows' multi-size PNG-in-ICO resource format.
#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(argc!=3)return 2;
    QSvgRenderer renderer(app.arguments()[1]);
    if(!renderer.isValid())return 3;
    QFile file(app.arguments()[2]);if(!file.open(QIODevice::WriteOnly))return 4;
    QList<int> sizes{16,20,24,32,40,48,64,96,128,256};
    QDataStream stream(&file);stream.setByteOrder(QDataStream::LittleEndian);
    stream<<quint16(0)<<quint16(1)<<quint16(sizes.size());
    QByteArray images;
    for(int edge:sizes) {
        QImage image(edge*3,edge*3,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
        QPainter painter(&image);renderer.render(&painter);painter.end();
        QByteArray output;
        QBuffer buffer(&output);buffer.open(QIODevice::WriteOnly);
        if(!image.scaled(edge,edge,Qt::KeepAspectRatio,Qt::SmoothTransformation).save(&buffer,"PNG"))return 5;
        stream<<quint8(edge%256)<<quint8(edge%256)<<quint8(0)<<quint8(0)<<quint16(1)<<quint16(32)
              <<quint32(output.size())<<quint32(6+16*sizes.size()+images.size());
        images+=output;
    }
    return stream.status()==QDataStream::Ok && file.write(images)==images.size()?0:6;
}

