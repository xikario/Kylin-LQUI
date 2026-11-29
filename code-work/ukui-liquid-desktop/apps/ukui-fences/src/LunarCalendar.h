#pragma once
#include <QDate>
#include <QString>

// 农历换算（1901-2098）。数据表由 lunardate 逐日核对生成，不做猜测。
// 仅用于显示「农历冬月廿八」这类文本，不参与任何时间计算。
namespace LunarCalendar {
QString describe(const QDate &date);
}
