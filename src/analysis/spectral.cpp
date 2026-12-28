#include "analysis/raster_internal.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <numeric>
#include <random>

namespace mygis::raster_detail {
namespace {
constexpr int maxBands=16;
constexpr size_t maxSamples=32768;
using Pixel=std::array<double,maxBands>;
using Matrix=std::array<Pixel,maxBands>;
using Pixels=std::vector<Pixel>;

QJsonArray array(const Pixel& values,int n) {
    QJsonArray out;
    for(int i=0;i<n;++i)out.append(values[i]);
    return out;
}

struct Source {
    int dim=0;
    QVector<int> ids;
    QVector<Band*> bands;
    explicit Source(GDALDataset& src,QVector<int> ordered):ids(std::move(ordered)) {
        if(ids.isEmpty())for(int i=1;i<=src.GetRasterCount();++i) {
            if(getBand(src,i).GetColorInterpretation()!=GCI_AlphaBand)ids<<i;
        }
        dim=int(ids.size());
        if(dim<2||dim>maxBands)fail("请选择 2 至 16 个光谱波段，透明度通道不参与分析。");
        for(int i:ids) {
            auto* band=&getBand(src,i);
            if(bands.contains(band))fail("波段重复会改变权重，请去掉重复项。");
            if(band->GetColorInterpretation()==GCI_AlphaBand||band->GetColorTable())
                fail("请排除透明通道和索引色波段。");
            auto type=band->GetRasterDataType();
            if(GDALDataTypeIsComplex(type)||type==GDT_Int64||type==GDT_UInt64)
                fail("请先将复数或 64 位整数转换为适合分析的实数波段。");
            bands<<band;
        }
    }
    // Read a stripe of a GDAL block at a time. Validity is the intersection of all band masks.
    template<class Fn>
    void visit(GDALDataset& src,double start,double amount,QString text,Fn fn) const {
        int w=src.GetRasterXSize(),h=src.GetRasterYSize();
        double done=0;
        for(int y=0;y<h;) {
            int ny=std::min(192,h-y);
            for(int x=0;x<w;) {
                int nx=std::min(w-x,256);
                progress(start+amount*done/(double(w)*h),text);
                Tile tile{x,y,nx,ny};
                std::vector<std::vector<double>> data;
                for(auto* b:bands)data.push_back(values(*b,tile));
                auto pixel=[&](int i,Pixel& point) {
                    for(int k=0;k<dim;++k) {
                        point[k]=data[k][i];
                        if(!std::isfinite(point[k]))return false;
                        if(std::abs(point[k])>1e90)fail("数值量级过大，先检查无数据值和波段单位。");
                    }
                    return true;
                };
                fn(tile,pixel);
                x+=nx;done+=nx*ny;
            }
            y+=ny;
        }
    }
};

struct Moments {
    Pixel mean{},scale{};
    Matrix cov{};
    qint64 count=0;
    int n;
    bool full;
    explicit Moments(int dim,bool matrix):n(dim),full(matrix) {}
    void add(const Pixel& value) {
        ++count;
        Pixel diff{};
        for(int i=0;i<n;++i) {
            diff[i]=value[i]-mean[i];
            mean[i]+=diff[i]/double(count);
        }
        for(int i=0;i<n;++i)for(int j=full?0:i;j<=i;++j)
            cov[i][j]+=diff[i]*(value[j]-mean[j]);
    }
    void finish(bool normalized) {
        if(count<2)fail("同时具有有效值的像元不足两个，请检查掩膜和无数据值。");
        for(int i=0;i<n;++i) {
            scale[i]=normalized?std::sqrt(std::max(cov[i][i],0.)/double(count-1)):1.;
            if(!(scale[i]>0))fail("存在常数波段，标准差为零。请去掉常数波段或关闭标准化。");
        }
        for(int i=0;i<n;++i)for(int j=0;j<=i;++j)
            cov[j][i]=cov[i][j]=cov[i][j]/double(count-1)/scale[i]/scale[j];
    }
    void transform(Pixel& p) const {
        for(int i=0;i<n;++i)p[i]=(p[i]-mean[i])/scale[i];
    }
};

struct Basis {
    Matrix rows{};
    Pixel roots{};
    double trace=0;
    // Jacobi diagonalization of the symmetric sample covariance matrix. The
    // largest-magnitude loading fixes each component's otherwise arbitrary sign.
    Basis(Matrix a,int n) {
        Matrix v{};
        for(int j=0;j<n;++j){trace+=a[j][j];v[j][j]=1.;}
        if(!(trace>0)||!std::isfinite(trace))fail("所选波段没有可用的光谱变化。");
        for(int step=0;;++step) {
            int p=0,q=1;
            for(int i=0;i<n;++i)for(int j=i+1;j<n;++j)
                if(std::abs(a[i][j])>std::abs(a[p][q])){p=i;q=j;}
            if(std::abs(a[p][q])<=trace*1e-15)break;
            if(step>100*n*n)fail("协方差矩阵未收敛。请检查输入波段。");
            const double tau=(a[q][q]-a[p][p])/(2*a[p][q]);
            double t=std::copysign(1.,tau)/(std::abs(tau)+std::hypot(1.,tau));
            double c=1./std::hypot(1.,t),s=t*c;
            a[p][p]-=t*a[p][q];a[q][q]+=t*a[p][q];a[p][q]=a[q][p]=0;
            for(int k=0;k<n;++k) {
                if(k!=p&&k!=q) {
                    const double x=a[k][p],y=a[k][q];
                    a[p][k]=a[k][p]=c*x-s*y;
                    a[q][k]=a[k][q]=s*x+c*y;
                }
                const double x=v[k][p],y=v[k][q];
                v[k][p]=c*x-s*y;v[k][q]=s*x+c*y;
            }
        }
        QVector<int> ids(n);std::iota(ids.begin(),ids.end(),0);
        std::stable_sort(ids.begin(),ids.end(),[&](int x,int y){return a[x][x]>a[y][y];});
        for(int k=0;k<n;++k) {
            int col=ids[k],dominant=0;
            for(int i=1;i<n;++i)if(std::abs(v[i][col])>std::abs(v[dominant][col]))dominant=i;
            for(int i=0;i<n;++i)rows[k][i]=v[i][col]*(v[dominant][col]<0?-1.:1.);
            roots[k]=std::max(a[col][col],0.);
        }
    }
};

Dataset output(GDALDataset& src,const QString& path,int bands,GDALDataType type) {
    auto creation=arguments({"TILED=YES","COMPRESS=DEFLATE","BIGTIFF=IF_SAFER","INTERLEAVE=BAND"});
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if(!driver)fail("GeoTIFF 驱动不可用。");
    Dataset ds(driver->Create(path.toUtf8(),src.GetRasterXSize(),src.GetRasterYSize(),bands,type,creation.List()));
    if(!ds)fail("无法创建结果影像。",true);
    Grid grid(src);
    if(grid.hasTransform)check(ds->SetGeoTransform(grid.gt),"像元定位写入失败。");
    if(src.GetSpatialRef())check(ds->SetSpatialRef(src.GetSpatialRef()),"坐标系写入失败。");
    if(auto* ap=src.GetMetadataItem(GDALMD_AREA_OR_POINT))
        check(ds->SetMetadataItem(GDALMD_AREA_OR_POINT,ap),"无法保留像元定位约定。");
    return ds;
}

Dataset projectComponents(GDALDataset& src,const QString& path,const Source& image,const Moments& m,
                          int k,QJsonObject& report) {
    const int n=image.dim;
    Basis basis(m.cov,n);
    auto ds=output(src,path,k,GDT_Float32);
    QJsonArray vectors;
    for(int b=0;b<n;++b) {
        vectors.append(array(basis.rows[b],n));
        if(b>=k)continue;
        auto& dst=getBand(*ds,b+1);
        check(dst.SetNoDataValue(missing),"主成分无数据值写入失败。");
        dst.SetDescription(QString("PC%1 (%2%)").arg(b+1).arg(100*basis.roots[b]/basis.trace,0,'f',2).toUtf8());
    }
    report["components"]=vectors;
    report["eigenvalues"]=array(basis.roots,n);
    report["outputs"]=k;
    report["trace"]=basis.trace;
    image.visit(src,.45,.54,"计算主成分影像",[&](Tile tile,auto pixel){
        int area=tile.w*tile.h;
        std::vector<float> scores(size_t(k)*area,std::numeric_limits<float>::quiet_NaN());
        Pixel v{};
        for(int i=0;i<area;++i) {
            if(!pixel(i,v))continue;
            m.transform(v);
            for(int b=0;b<k;++b) {
                double score=std::inner_product(v.cbegin(),v.cbegin()+n,basis.rows[b].cbegin(),0.);
                if(!std::isfinite(score)||std::abs(score)>std::numeric_limits<float>::max())fail("主成分超出单精度范围。");
                scores[b*area+i]=float(score);
            }
        }
        for(int b=0;b<k;++b)
            check(getBand(*ds,b+1).RasterIO(GF_Write,tile.x,tile.y,tile.w,tile.h,
                scores.data()+b*area,tile.w,tile.h,GDT_Float32,0,0),"写入主成分失败。");
    });
    return ds;
}


double squared(const Pixel& a,const Pixel& b,int n) {
    double sum=0;
    for(int j=0;j<n;++j) {double d=a[j]-b[j];sum+=d*d;}
    return sum;
}
int closest(const Pixel& x,const Pixels& means,int dim) {
    int index=0;
    double best=squared(x,means[0],dim);
    for(int i=1;i<int(means.size());++i) {
        double cost=squared(x,means[i],dim);
        if(cost<best){best=cost;index=i;}
    }
    return index;
}

struct Clustering {
    Pixels centers;
    int iterations=0;
    bool converged=false;
    Clustering(Pixels& sample,int k,int n) {
        if(int(sample.size())<k)fail("有效像元数量小于类别数。");
        std::mt19937_64 rng(7451257);
        centers.push_back(sample[rng()%sample.size()]);
        std::vector<double> distance(sample.size(),std::numeric_limits<double>::infinity());
        while(int(centers.size())<k) {
            progress();
            double sum=0;
            for(size_t i=0;i<sample.size();++i) {
                distance[i]=std::min(distance[i],squared(sample[i],centers.back(),n));
                sum+=distance[i];
            }
            if(!(sum>0))fail("训练样本中不同光谱的数量少于指定的类别数，请减少类别数。");
            auto pick=std::ldexp(double(rng()>>11),-53)*sum;
            size_t best=0;
            for(size_t i=0;i<sample.size();++i) {
                if(distance[i]>0)best=i;
                pick-=distance[i];
                if(pick<0)break;
            }
            centers.push_back(sample[best]);
        }
        std::vector<int> labels(sample.size(),-1);
        for(int pass=0;pass<60;++pass) {
            progress(.35+.2*pass/60.,QString("优化光谱类别，第 %1 轮").arg(pass+1));
            ++iterations;
            std::vector<int> counts(k);
            Pixels sums(k);
            int changed=0;
            for(size_t i=0;i<sample.size();++i) {
                auto& value=sample[i];
                int group=closest(value,centers,n);
                if(labels[i]!=group){++changed;labels[i]=group;}
                ++counts[group];
                for(int b=0;b<n;++b)sums[group][b]+=value[b];
            }
            if(!changed){converged=true;break;}
            for(int j=0;j<k;++j) {
                if(!counts[j])fail("迭代中出现空类别，请减少类别数后重试。");
                for(int b=0;b<n;++b)centers[j][b]=sums[j][b]/counts[j];
            }
        }
        std::stable_sort(centers.begin(),centers.end(),[n](auto& a,auto& b){
            return std::accumulate(a.cbegin(),a.cbegin()+n,0.)<std::accumulate(b.cbegin(),b.cbegin()+n,0.);
        });
    }
};

Dataset cluster(GDALDataset& src,const QString& path,const Source& image,const Moments& m,
                Pixels& samples,int k,QJsonObject& report) {
    const int n=image.dim;
    for(auto& x:samples)m.transform(x);
    Clustering model(samples,k,n);
    auto ds=output(src,path,1,GDT_Byte);
    auto& dst=getBand(*ds,1);
    check(dst.SetNoDataValue(0),"无法为聚类结果标记无效值。");
    dst.SetDescription("K-means");
    GDALColorTable colors(GPI_RGB);
    const GDALColorEntry empty{0,0,0,0};
    colors.SetColorEntry(0,&empty);
    QJsonArray centers,hex;
    for(int i=0;i<k;++i) {
        static const QStringList palette{
            "#23649a","#279581","#ecaf48","#8969ad","#d4654a","#75bbd1",
            "#566948","#db82aa","#a67642","#3d4669","#b7d062","#f5c9a9"};
        auto c=i<palette.size()?QColor(palette.at(i)):QColor::fromHsv((200+137*i)%360,130+18*(i%4),161+26*(i%4));
        const GDALColorEntry val{short(c.red()),short(c.green()),short(c.blue()),255};
        colors.SetColorEntry(i+1,&val);
        hex.append(c.name());
        Pixel mean{};
        for(int b=0;b<n;++b)mean[b]=model.centers[i][b]*m.scale[b]+m.mean[b];
        centers.append(array(mean,n));
    }
    check(dst.SetColorTable(&colors),"分类色表写入失败。");
    std::vector<qint64> counts(k);
    image.visit(src,.55,.44,"逐像元匹配光谱类别",[&](Tile tile,auto pixel){
        int area=tile.w*tile.h;
        std::vector<GByte> result(area,0);
        Pixel spectrum{};
        for(int i=0;i<area;++i) {
            if(!pixel(i,spectrum))continue;
            m.transform(spectrum);
            int id=closest(spectrum,model.centers,n);
            result[i]=GByte(1+id);
            ++counts[id];
        }
        check(dst.RasterIO(GF_Write,tile.x,tile.y,tile.w,tile.h,
            result.data(),tile.w,tile.h,GDT_Byte,0,0),"写入聚类结果失败。");
    });
    QJsonArray totals;
    for(auto count:counts)totals.append(count);
    report["counts"]=totals;report["centers"]=centers;report["colors"]=hex;
    report["samples"]=qint64(samples.size());report["iterations"]=model.iterations;
    report["converged"]=model.converged;
    return ds;
}
}

Dataset spectral(GDALDataset& src,const QString& path,const RasterJob& job) {
    Source image(src,job.bandOrder);
    const bool pca=job.op=="pca";
    int k=pca?(job.components==0?image.dim:job.components):job.classes;
    if(pca&&(k<1||k>image.dim))fail("输出主成分数需要介于 1 和参与的波段数之间。");
    if(!pca&&(k<2||k>24))fail("类别数请设为 2 至 24。");
    Moments m(image.dim,pca);
    Pixels sample;
    std::mt19937_64 rng(928373);
    image.visit(src,0,pca?.45:.35,pca?"计算波段协方差":"提取均匀随机样本",[&](Tile tile,auto pixel){
        Pixel p{};
        for(int i=0;i<tile.w*tile.h;++i) {
            if(!pixel(i,p))continue;
            m.add(p);
            if(pca)continue;
            if(sample.size()<maxSamples)sample.push_back(p);
            else {
                auto pick=rng()%uint64_t(m.count);
                if(pick<maxSamples)sample[pick]=p;
            }
        }
    });
    m.finish(job.standardize);
    QJsonArray inputs;
    for(int id:image.ids)inputs.append(id);
    QJsonObject report{{"method",job.op},{"count",m.count},{"bands",inputs},
        {"means",array(m.mean,m.n)},{"scales",array(m.scale,m.n)},{"standardized",job.standardize},
        {"width",src.GetRasterXSize()},{"height",src.GetRasterYSize()}};
    auto ds=pca?projectComponents(src,path,image,m,k,report):cluster(src,path,image,m,sample,k,report);
    auto data=QJsonDocument(report).toJson(QJsonDocument::Compact);
    check(ds->SetMetadataItem("MYGIS_ANALYSIS",data.constData()),"保存分析报告失败。");
    return ds;
}
} // namespace mygis::raster_detail

