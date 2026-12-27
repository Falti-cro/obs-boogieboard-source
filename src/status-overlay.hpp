#pragma once
#include "connection.hpp"
#include <QImage>
#include <QPainter>
#include <QColor>
inline QColor connection_color(ConnectionState state){
 switch(state){
 case ConnectionState::Connecting:return QColor(255,194,71);
 case ConnectionState::Bluetooth:return QColor(38,133,255);
 case ConnectionState::Usb:return QColor(239,59,59);
 default:return QColor(128,128,128);
 }
}
// A concentric circular LED with a contrasting ring; orientation independent.
// Draw only on a display image, after resolving the handwriting raster.
inline void paint_connection_indicator(QImage&image,ConnectionState state){
 if(image.isNull())return;
 QPainter p(&image);p.setRenderHint(QPainter::Antialiasing,true);p.setPen(Qt::NoPen);
 const QPointF c(34,image.height()-34);
 p.setBrush(QColor(24,24,24,230));p.drawEllipse(c,22,22);
 p.setBrush(QColor(244,244,244));p.drawEllipse(c,19,19);
 p.setBrush(connection_color(state));p.drawEllipse(c,16,16);
}
