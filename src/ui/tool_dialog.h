#pragma once
#include "analysis/operation.h"
#include <QDialog>
class QComboBox;
class QCheckBox;
class QLineEdit;
class QDoubleSpinBox;
class QLabel;
class QFormLayout;
class QListWidget;
class QVBoxLayout;
namespace mygis {
QString outputFolder();
QComboBox* spatialReferences(const Project& project,QString preferred="4326");
QWidget* withReferenceSearch(QComboBox* box);
void setReferenceCode(QComboBox* box,QString code);
QString targetReference(const QComboBox* box);
class ToolDialog final : public QDialog {
    const Project& project;
    QString id;
    QRectF clip;
    QVBoxLayout* content=nullptr;
    QFormLayout* form=nullptr;
    QComboBox *a=nullptr,*b=nullptr,*bandA=nullptr,*bandB=nullptr,*field=nullptr,*crs=nullptr;
    QComboBox *nullMode=nullptr,*preset=nullptr;
    QComboBox *format=nullptr,*type=nullptr,*resampling=nullptr,*storage=nullptr;
    QLineEdit *output=nullptr,*expression=nullptr,*name=nullptr;
    QDoubleSpinBox *factorB=nullptr,*offsetB=nullptr;
    QDoubleSpinBox *value=nullptr,*factor=nullptr,*offset=nullptr,*noData=nullptr;
    QComboBox *surfaceField=nullptr,*surfaceRef=nullptr;
    QDoubleSpinBox *surfaceCell=nullptr,*surfaceRadius=nullptr,*surfacePower=nullptr;
    QDoubleSpinBox *leastPoints=nullptr,*mostPoints=nullptr;
    void surfaceControls();
    SurfaceOptions surfaceOptions()const;
    QComboBox *heightChoice=nullptr,*slopeChoice=nullptr;
    QDoubleSpinBox *azimuth=nullptr,*altitude=nullptr,*exaggeration=nullptr;
    QComboBox* qaPolicy=nullptr;
    QCheckBox *qaAlign=nullptr,*qaCalibrate=nullptr;
    QCheckBox* standardize=nullptr;
    QCheckBox* diagonal=nullptr;
    QCheckBox *onlyA=nullptr,*onlyB=nullptr,*repair=nullptr,*byte=nullptr,*pyramids=nullptr,*independent=nullptr;
    QListWidget* sources=nullptr;
    QLabel *info=nullptr,*warning=nullptr;
    QString lastPath,lastBandOrder,lastTitle,extension;
    void calibrationPreset();
    QString baseName;
    void group(const QString& title);
    QComboBox* layerBox(bool raster,bool second);
    void createInputs();
    void createOptions();
    void createOutput();
    void updateInputs();
    void updateOutput();
    void previewStack();
    void apply();
public:
    Operation request;
    bool drawClip=false;
    ToolDialog(QWidget* parent,const Project& p,QString tool,QRectF extent={});
};
void batchConvert(QWidget* parent);
}
