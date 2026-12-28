#pragma once
#include "core/model.h"
namespace mygis {
struct TableRead {
    QString sheet,encoding;
    QString delimiter="AUTO";
    bool header=true;
    bool readSchema=false;
};
struct TableMapping {
    QString crs;
    int x=-1,y=-1,wkt=-1;
    bool inferNumbers=true;
};
void inferTableNumbers(VectorData& rows,int skip=-1);
bool isTable(const QString& path);
VectorData tableRows(const QString& path,const TableRead& read,int limit=0);
TableMapping suggestedMapping(const VectorData& data);
VectorData locateRows(VectorData data,const TableMapping& mapping);
}

