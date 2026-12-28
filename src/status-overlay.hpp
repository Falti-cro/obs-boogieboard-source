#pragma once
#include "connection.hpp"
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QColor>
#include <QTransform>
#include <algorithm>
#include <cmath>

// Small transparent display-only sprites. No font or external icon assets.
constexpr int status_width=100,status_height=52,pen_size=50,pen_tip_x=4,pen_tip_y=45;
inline QColor connection_color(ConnectionState state){
 switch(state){
 case ConnectionState::Connecting:return QColor(255,194,71);
 case ConnectionState::Bluetooth:return QColor(38,133,255);
 case ConnectionState::Usb:return QColor(239,59,59);
 default:return QColor(128,128,128);
 }
}
inline void outlined_path(QPainter& p,const QPainterPath& path,const QColor& color,double weight=3.0){
 p.setBrush(Qt::NoBrush);
 p.setPen(QPen(QColor(20,20,20,235),weight+4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(path);
 p.setPen(QPen(QColor(250,250,250),weight+2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(path);
 p.setPen(QPen(color,weight,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(path);
}
inline QImage status_sprite(ConnectionState state,bool usb_selected,const QColor& ink){
 QImage image(status_width,status_height,QImage::Format_RGBA8888_Premultiplied);image.fill(Qt::transparent);
 QPainter p(&image);p.setRenderHint(QPainter::Antialiasing,true);
 bool usb=state==ConnectionState::Usb||(state!=ConnectionState::Bluetooth&&usb_selected);
 QPainterPath symbol;
 if(usb){
  symbol.moveTo(24,7);symbol.lineTo(24,39);
  symbol.moveTo(19,12);symbol.lineTo(24,7);symbol.lineTo(29,12);
  symbol.moveTo(24,29);symbol.lineTo(13,20);symbol.lineTo(13,14);
  symbol.moveTo(24,33);symbol.lineTo(35,24);symbol.lineTo(35,19);
 }else{
  symbol.moveTo(24,7);symbol.lineTo(35,17);symbol.lineTo(13,36);
  symbol.moveTo(13,15);symbol.lineTo(35,35);symbol.lineTo(24,45);symbol.lineTo(24,7);
 }
 const QColor color=connection_color(state);outlined_path(p,symbol,color,3.8);
 if(usb){
  p.setPen(QPen(QColor(250,250,250),1.5));p.setBrush(color);p.drawEllipse(QPointF(24,41),3.7,3.7);
  p.drawEllipse(QPointF(13,12),2.7,2.7);p.drawRect(QRectF(32.4,14.4,5.2,5.2));
 }
 if(state==ConnectionState::Disconnected){
  QPainterPath slash;slash.moveTo(7,7);slash.lineTo(41,45);outlined_path(p,slash,color,4);
 }
 // Ring stays visible for both black and white ink; colour is exact.
 const QPointF c(75,26);p.setPen(Qt::NoPen);
 p.setBrush(QColor(20,20,20,235));p.drawEllipse(c,22,22);
 p.setBrush(QColor(250,250,250));p.drawEllipse(c,19,19);
 p.setBrush(ink);p.drawEllipse(c,16,16);
 p.end();return image;
}
inline QImage pen_sprite(){
 QImage image(pen_size,pen_size,QImage::Format_RGBA8888_Premultiplied);image.fill(Qt::transparent);
 QPainter p(&image);p.setRenderHint(QPainter::Antialiasing,true);
 // The bottom-left nib, not the sprite center, is the tracked position.
 QPainterPath silhouette;
 silhouette.moveTo(pen_tip_x,pen_tip_y);silhouette.lineTo(9,31);
 silhouette.lineTo(35,5);silhouette.quadTo(39,1,44,6);
 silhouette.quadTo(49,11,45,15);silhouette.lineTo(19,41);
 silhouette.closeSubpath();
 p.setPen(QPen(QColor(10,10,10),4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
 p.setBrush(QColor(24,24,24));p.drawPath(silhouette);
 p.setPen(QPen(QColor(250,250,250),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(silhouette);
 p.setPen(QPen(QColor(245,245,245),2,Qt::SolidLine,Qt::RoundCap));p.drawLine(QPointF(11,30),QPointF(20,39));
 p.drawLine(QPointF(32,8),QPointF(42,18));
 p.end();return image;
}
// A brief acknowledgement of a successful PNG commit, independent of ink.
constexpr int save_icon_size=48;
struct SaveFlash {
 double until_ms=0;
 void record(bool success,double now_ms){if(success)until_ms=now_ms+1000.;}
 bool visible(double now_ms)const{return until_ms>now_ms;}
};
inline QImage save_sprite(){
 QImage image(save_icon_size,save_icon_size,QImage::Format_RGBA8888_Premultiplied);image.fill(Qt::transparent);
 QPainter p(&image);p.setRenderHint(QPainter::Antialiasing,true);
 QPainterPath body;
 body.moveTo(6,5);body.lineTo(34,5);body.lineTo(42,13);body.lineTo(42,42);body.lineTo(6,42);body.closeSubpath();
 p.setPen(QPen(QColor(15,15,15,235),5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
 p.setBrush(QColor(36,43,48));p.drawPath(body);
 p.setPen(QPen(QColor(250,250,250),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(body);
 p.setPen(Qt::NoPen);p.setBrush(QColor(230,235,237));p.drawRoundedRect(QRectF(13,6,19,14),1,1);
 p.setBrush(QColor(36,43,48));p.drawRect(QRectF(25,7,4,10));
 p.setBrush(QColor(80,213,122));p.drawRoundedRect(QRectF(12,26,24,14),2,2);
 p.setPen(QPen(QColor(24,62,38),2));p.drawLine(QPointF(17,31),QPointF(31,31));p.drawLine(QPointF(17,35),QPointF(31,35));
 p.end();return image;
}
// Portrait is for a source rotated +90 degrees clockwise in OBS. Design
// the panel in final screen coordinates, then map its rectangle and pixels
// back into the original landscape canvas (inverse 90-degree rotation).
struct OverlayRegion {int x,y,w,h;};
inline OverlayRegion inverse_portrait(OverlayRegion r,int canvas_height){
 return {r.y,canvas_height-r.x-r.w,r.h,r.w};
}
inline OverlayRegion status_region(bool portrait,int width,int height){
 if(portrait)return inverse_portrait({10,width-60,status_width,status_height},height);
 return {10,height-60,status_width,status_height};
}
inline OverlayRegion save_region(bool portrait,bool status_visible,int width,int height){
 int x=status_visible?116:10;
 if(portrait)return inverse_portrait({x,width-58,save_icon_size,save_icon_size},height);
 return {x,height-58,save_icon_size,save_icon_size};
}
inline QImage orient_overlay(const QImage& image,bool portrait){
 if(!portrait)return image;
 return image.transformed(QTransform().rotate(-90),Qt::FastTransformation).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
}
// The vendor digitizer's RDY flag is hover/proximity. Plain HID pen reports
// may only advertise contact. Expire stale positions if no out-of-range report
// arrives (e.g. power-off or pen removed from detection range).
struct PenPointer {
 double x=0,y=0,last_ms=0;bool in_range=false;
 void reset(){in_range=false;}
 void update(double px,double py,bool down,uint8_t flags,double now_ms){
  if((flags&0xf0)||(!(flags&0x04)&&!down)||!std::isfinite(px)||!std::isfinite(py)){reset();return;}
  x=std::clamp(px,0.,1.);y=std::clamp(py,0.,1.);last_ms=now_ms;in_range=true;
 }
 bool visible(double now_ms)const{return in_range&&now_ms>=last_ms&&now_ms-last_ms<=500.;}
};
struct PenRegion {int x=0,y=0,sx=0,sy=0,w=0,h=0;};
inline PenRegion pen_region(double x,double y,int width,int height){
 int px=int(std::lround(x*(width-1)))-pen_tip_x;
 int py=int(std::lround(y*(height-1)))-pen_tip_y;
 int dx=std::max(0,px),dy=std::max(0,py);
 return {dx,dy,dx-px,dy-py,std::max(0,std::min(width,px+pen_size)-dx),std::max(0,std::min(height,py+pen_size)-dy)};
}
