#include "ScrollStitcher.h"
#include <QPainter>
#include <QHash>
#include <QtMath>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace {
constexpr int columns=48;
constexpr int maxHeight=30000; // Stay within Qt 5 raster painting coordinates.
constexpr qint64 maxPixels=24LL*1024*1024;
QImage signature(const QImage &frame) {
    QImage rows(columns,frame.height(),QImage::Format_Grayscale8);
    if(rows.isNull())return {};
    for(int y=0;y<frame.height();++y){
        const auto *line=reinterpret_cast<const QRgb*>(frame.constScanLine(y));
        auto *out=rows.scanLine(y);
        for(int k=0;k<columns;++k){
            // Scatter columns across the interior, clear of scrollbars and window edges.
            const int x=(k+1)*frame.width()/(columns+1);
            out[k]=uchar(qGray(line[x]));
        }
    }
    return rows;
}
float error(const QImage &old,const QImage &now,int offset,int begin,int length,int stride,float cutoff) {
    const int count=(length+stride-1)/stride*columns;
    const int budget=qCeil(cutoff*count);
    int sum=0;
    for(int y=begin;y<begin+length;y+=stride){
        const auto *a=old.constScanLine(y+qMax(0,offset));
        const auto *b=now.constScanLine(y+qMax(0,-offset));
        for(int x=0;x<columns;++x)sum+=std::abs(int(a[x])-int(b[x]));
        if(sum>budget)return std::numeric_limits<float>::infinity();
    }
    return float(sum)/count;
}
int channelDifference(QRgb a,QRgb b){
    return std::max({std::abs(qRed(a)-qRed(b)),std::abs(qGreen(a)-qGreen(b)),std::abs(qBlue(a)-qBlue(b))});
}
QImage smoothRows(const QImage &rows){
    QImage out(rows.size(),QImage::Format_Grayscale8);
    if(out.isNull())return {};
    for(int y=0;y<rows.height();++y){
        auto *line=out.scanLine(y);
        const auto *a=rows.constScanLine(qMax(0,y-2)),*b=rows.constScanLine(qMax(0,y-1));
        const auto *c=rows.constScanLine(y),*d=rows.constScanLine(qMin(rows.height()-1,y+1));
        const auto *e=rows.constScanLine(qMin(rows.height()-1,y+2));
        for(int x=0;x<columns;++x)line[x]=uchar((a[x]+2*b[x]+3*c[x]+2*d[x]+e[x]+4)/9);
    }
    return out;
}
QRgb verticalAverage(const QImage &img,int x,int y){
    int red=0,green=0,blue=0;
    for(int j=-3;j<=3;++j){
        const auto pixel=reinterpret_cast<const QRgb*>(img.constScanLine(qBound(0,y+j,img.height()-1)))[x];
        red+=qRed(pixel);green+=qGreen(pixel);blue+=qBlue(pixel);
    }
    return qRgb(red/7,green/7,blue/7);
}
bool sameContent(const QImage &old,const QImage &now,int offset,bool tolerateLocalChange,bool subpixel=false){
    const int overlap=old.height()-std::abs(offset),w=old.width();
    const int dx=qMax(1,w/240),dy=qMax(1,overlap/160);
    int badTiles=0,checkedTotal=0,badTotal=0,edgesTotal=0,badEdgesTotal=0;
    for(int blockY=0;blockY<4;++blockY)for(int blockX=0;blockX<6;++blockX){
        int checked=0,bad=0,edges=0,badEdges=0;
        for(int y=blockY*overlap/4;y<(blockY+1)*overlap/4;y+=dy){
            const auto *a=reinterpret_cast<const QRgb*>(old.constScanLine(y+qMax(0,offset)));
            const auto *b=reinterpret_cast<const QRgb*>(now.constScanLine(y+qMax(0,-offset)));
            for(int x=blockX*w/6;x<(blockX+1)*w/6;x+=dx){
                bool mismatch=channelDifference(a[x],b[x])>28;
                if(mismatch && subpixel){
                    const QRgb left=verticalAverage(old,x,y+qMax(0,offset));
                    const QRgb right=verticalAverage(now,x,y+qMax(0,-offset));
                    mismatch=channelDifference(left,right)>24;
                }
                const int nx=qMin(x+1,w-1);
                const bool edge=channelDifference(a[x],a[nx])>18 || channelDifference(b[x],b[nx])>18;
                ++checked;bad+=mismatch;edges+=edge;badEdges+=edge&&mismatch;
            }
        }
        if(bad>qMax(2,checked/25) || badEdges>qMax(3,edges/5)){
            if(!tolerateLocalChange || ++badTiles>3)return false;
        }
        checkedTotal+=checked;badTotal+=bad;edgesTotal+=edges;badEdgesTotal+=badEdges;
    }
    return badTotal<=qMax(3,checkedTotal/25) && badEdgesTotal<=qMax(4,edgesTotal/5);
}
QHash<QByteArray,int> uniqueRows(const QImage &rows,int x,int width) {
    QHash<QByteArray,int> positions;
    for(int y=0;y<rows.height();++y){
        const QByteArray row(reinterpret_cast<const char*>(rows.constScanLine(y))+x,width);
        auto it=positions.find(row);
        if(it==positions.end())positions.insert(row,y);
        else it.value()=-1;
    }
    return positions;
}
bool exactOffset(const QImage &old,const QImage &now,int minimum,int maximum,int &offset) {
    // Independent lanes let unchanged text vote even while a hover button,
    // scrollbar or part of a chat card redraws somewhere else in that row.
    QHash<int,int> votes;
    for(int x=0;x<columns;x+=columns/3){
        const auto oldRows=uniqueRows(old,x,columns/3),newRows=uniqueRows(now,x,columns/3);
        for(auto it=newRows.constBegin();it!=newRows.constEnd();++it){
            if(it.value()<0)continue;
            const int oldY=oldRows.value(it.key(),-1),dy=oldY-it.value();
            if(oldY>=0 && dy>=minimum && dy<=maximum)++votes[dy];
        }
    }
    int best=0,runnerUp=0;
    for(auto it=votes.constBegin();it!=votes.constEnd();++it){
        if(it.value()>best){runnerUp=best;best=it.value();offset=it.key();}
        else runnerUp=qMax(runnerUp,it.value());
    }
    return best>=5 && best>=3*runnerUp;
}
double fractionalStep(const QImage &oldRows,const QImage &newRows,int offset){
    // Estimate the fraction of a device row left after integer registration.
    // Accumulating this fraction avoids losing a row on every third smooth-scroll frame.
    const auto old=smoothRows(oldRows),now=smoothRows(newRows);
    if(old.isNull()||now.isNull())return 0.;
    const int length=old.height()-std::abs(offset);
    QVector<double> estimates;
    for(int block=0;block<8;++block){
        double product=0,energy=0;int samples=0;
        const int end=(block+1)*length/8-2;
        for(int y=block*length/8+2;y<end;y+=qMax(1,length/220)){
            const int i=y+qMax(0,offset),j=y+qMax(0,-offset);
            const auto *a=old.constScanLine(i),*b=now.constScanLine(j);
            for(int x=0;x<columns;++x){
                const double gradient=(old.constScanLine(i+1)[x]-old.constScanLine(i-1)[x]
                                       +now.constScanLine(j+1)[x]-now.constScanLine(j-1)[x])*.25;
                const int delta=int(b[x])-int(a[x]);
                if(std::abs(gradient)<3 || std::abs(delta)>1.5*std::abs(gradient)+2)continue;
                product+=gradient*delta;energy+=gradient*gradient;++samples;
            }
        }
        if(samples>=6)estimates.append(product/energy);
    }
    if(estimates.isEmpty())return 0.;
    std::sort(estimates.begin(),estimates.end());
    return qBound(-.8,estimates[estimates.size()/2],.8);
}
bool match(const QImage &old,const QImage &now,const QImage &oldFrame,const QImage &frame,int &offset) {
    const int h=old.height(),limit=h*2/3;
    const int wideLimit=h-qMin(h,qMax(32,h/5));
    if(exactOffset(old,now,-wideLimit,wideLimit,offset)&&sameContent(oldFrame,frame,offset,true))return true;
    // Browser smooth scrolling can rasterize the same glyph between two
    // device rows. Rank integer offsets on softened row profiles, then verify
    // only promising offsets against colour pixels in the actual viewport.
    const auto a=smoothRows(old),b=smoothRows(now);
    if(a.isNull()||b.isNull())return false;
    QVector<QPair<float,int>> ranked;ranked.reserve(2*limit+1);
    for(int dy=-limit;dy<=limit;++dy){
        const int overlap=h-std::abs(dy);
        const float value=error(a,b,dy,0,overlap,qMax(1,overlap/79),4.0f);
        if(std::isfinite(value))ranked.append({value,dy});
    }
    std::sort(ranked.begin(),ranked.end());
    float best=std::numeric_limits<float>::infinity(),other=best;
    int bestOffset=0;
    const int candidates=qMin(24,ranked.size());
    for(int i=0;i<candidates;++i){
        const int dy=ranked[i].second,overlap=h-std::abs(dy);
        const float value=error(a,b,dy,0,overlap,1,2.8f);
        if(!std::isfinite(value)||!sameContent(oldFrame,frame,dy,true,true))continue;
        if(value<best){
            if(std::abs(bestOffset-dy)>2)other=qMin(best,other);
            best=value;bestOffset=dy;
        }else if(std::abs(bestOffset-dy)>2)other=qMin(value,other);
    }
    if(!std::isfinite(best)||other-best<.35f)return false;
    offset=bestOffset;return true;
}
}
ScrollStitcher::ScrollStitcher(const QImage &first):frameSize(first.size()),bottom(first.height()) {
    auto base=first.convertToFormat(QImage::Format_RGB32);
    base.setDevicePixelRatio(1);
    strips.append(base);lastFrame=base;lastAccepted=signature(base);lastObserved=lastAccepted;
}
ScrollStitcher::Result ScrollStitcher::add(const QImage &input) {
    if(input.isNull()||input.size()!=frameSize||lastAccepted.isNull())return NoOverlap;
    auto frame=input.convertToFormat(QImage::Format_RGB32);frame.setDevicePixelRatio(1);
    const auto rows=signature(frame);
    if(rows.isNull())return LimitReached;
    if(rows==lastObserved)return lastResult==Extended||lastResult==Revisited?Unchanged:lastResult;
    lastObserved=rows;
    if(rows==lastAccepted)return lastResult=Unchanged;
    int offset=0;
    if(!match(lastAccepted,rows,lastFrame,frame,offset))return lastResult=NoOverlap;
    return accept(frame,rows,precisePosition+offset+fractionalStep(lastAccepted,rows,offset));
}
ScrollStitcher::Result ScrollStitcher::recover(const QImage &input){
    if(strips.size()<2 || input.size()!=frameSize)return NoOverlap;
    const auto frame=input.convertToFormat(QImage::Format_RGB32);
    if(frame.isNull())return LimitReached;
    const auto rows=signature(frame);
    if(rows.isNull())return LimitReached;
    if(rows==recoveryTried)return NoOverlap;
    recoveryTried=rows;
    if(canvasRows.isNull()){
        canvasRows=QImage(columns,height(),QImage::Format_Grayscale8);
        if(canvasRows.isNull())return LimitReached;
        int y=0;
        for(const auto &strip:strips){
            const auto band=signature(strip);
            if(band.isNull()){canvasRows={};return LimitReached;}
            for(int j=0;j<band.height();++j)std::memcpy(canvasRows.scanLine(y++),band.constScanLine(j),columns);
        }
    }
    int y=0;
    // Reacquire only inside material already captured. An unseen gap must
    // never be filled by guessing how many wheel ticks were delivered.
    if(!exactOffset(canvasRows,rows,0,height()-frame.height(),y))return NoOverlap;
    QImage known(frameSize,QImage::Format_RGB32);
    if(known.isNull())return LimitReached;
    int start=0;
    for(const auto &strip:strips){
        const int end=start+strip.height();
        for(int row=qMax(start,y);row<qMin(end,y+frame.height());++row)
            std::memcpy(known.scanLine(row-y),strip.constScanLine(row-start),size_t(frame.width())*4);
        start=end;if(start>=y+frame.height())break;
    }
    if(!sameContent(known,frame,0,true))return NoOverlap;
    return accept(frame,rows,top+y);
}
ScrollStitcher::Result ScrollStitcher::accept(const QImage &frame,const QImage &rows,double nextPosition){
    const int next=qRound(nextPosition),offset=next-position;
    const int newTop=qMin(top,next),newBottom=qMax(bottom,next+frameSize.height());
    const int newHeight=newBottom-newTop;
    if(newHeight>maxHeight||qint64(newHeight)*frameSize.width()>maxPixels)return lastResult=LimitReached;
    if(newTop<top || newBottom>bottom){
        const bool prepend=newTop<top;
        const int extra=prepend?top-newTop:newBottom-bottom;
        const auto strip=frame.copy(0,prepend?0:frame.height()-extra,frame.width(),extra);
        if(strip.isNull())return lastResult=LimitReached;
        if(prepend)strips.prepend(strip);else strips.append(strip);
        canvasRows={};recoveryTried={};
        lastResult=Extended;
    } else lastResult=offset==0?Unchanged:Revisited;
    precisePosition=nextPosition;position=next;top=newTop;bottom=newBottom;lastFrame=frame;lastAccepted=rows;lastObserved=rows;
    return lastResult;
}
QImage ScrollStitcher::image() const {
    if(strips.size()==1)return strips.first();
    QImage result(frameSize.width(),height(),QImage::Format_RGB32);
    if(result.isNull())return {};
    int y=0;
    for(const auto &strip:strips){
        for(int row=0;row<strip.height();++row)
            std::memcpy(result.scanLine(y++),strip.constScanLine(row),size_t(frameSize.width())*4);
    }
    return result;
}
QImage ScrollStitcher::preview(QSize bounds) const {
    auto size=QSize(frameSize.width(),height()).scaled(bounds,Qt::KeepAspectRatio).expandedTo(QSize(1,1));
    QImage result(size,QImage::Format_RGB32);result.fill(Qt::black);
    QPainter painter(&result);
    int y=0;
    for(const auto &strip:strips){
        const int begin=qRound(double(y)*size.height()/height());
        y+=strip.height();
        const int end=qRound(double(y)*size.height()/height());
        if(end>begin)painter.drawImage(QRect(0,begin,size.width(),end-begin),strip);
    }
    return result;
}
