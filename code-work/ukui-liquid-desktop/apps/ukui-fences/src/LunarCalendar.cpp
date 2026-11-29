#include "LunarCalendar.h"
#include <QtGlobal>

// 字段含义见 kLunarYears 注释。基准：1901 农历正月初一 = 1901-02-19。
// 农历表 1901-2096，每年三项：{整年天数, 闰月(0=无), 月大小位图(正月在 bit0)}
struct LunarYear { quint16 days; quint8 leap; quint16 longMonths; };
static const LunarYear kLunarYears[] = {
    {354, 0, 0x752u}, {355, 0, 0xEA5u}, {383, 5, 0x164Au}, {354, 0, 0x64Bu}, {355, 0, 0xA9Bu},
    {384, 4, 0x1556u}, {354, 0, 0x56Au}, {355, 0, 0xB59u}, {384, 2, 0x1752u}, {354, 0, 0x752u},
    {384, 6, 0x1B25u}, {354, 0, 0xB25u}, {354, 0, 0xA4Bu}, {384, 5, 0x14ABu}, {354, 0, 0x2ADu},
    {355, 0, 0x56Bu}, {384, 2, 0xB69u}, {355, 0, 0xDA9u}, {384, 7, 0x1D92u}, {354, 0, 0xE92u},
    {354, 0, 0xD25u}, {384, 5, 0x1A4Du}, {354, 0, 0xA56u}, {354, 0, 0x2B6u}, {385, 4, 0x15B5u},
    {354, 0, 0x6D4u}, {355, 0, 0xEA9u}, {384, 2, 0x1E92u}, {354, 0, 0xE92u}, {383, 6, 0xD26u},
    {354, 0, 0x52Bu}, {355, 0, 0xA57u}, {384, 5, 0x12D6u}, {355, 0, 0xB5Au}, {354, 0, 0x6D4u},
    {384, 3, 0xEC9u}, {354, 0, 0x749u}, {384, 7, 0x1693u}, {354, 0, 0xA93u}, {354, 0, 0x52Bu},
    {384, 6, 0xA5Bu}, {355, 0, 0xAADu}, {354, 0, 0x56Au}, {385, 4, 0x1B55u}, {354, 0, 0xBA4u},
    {354, 0, 0xB49u}, {384, 2, 0x1A93u}, {354, 0, 0xA95u}, {384, 7, 0x152Du}, {354, 0, 0x536u},
    {355, 0, 0xAADu}, {384, 5, 0x15AAu}, {354, 0, 0x5B2u}, {355, 0, 0xBA5u}, {384, 3, 0x1D4Au},
    {354, 0, 0xD4Au}, {383, 8, 0xA95u}, {355, 0, 0xA97u}, {354, 0, 0x556u}, {384, 6, 0xAB5u},
    {355, 0, 0xAD5u}, {354, 0, 0x6D2u}, {384, 4, 0xEA5u}, {355, 0, 0xEA5u}, {353, 0, 0x64Au},
    {384, 3, 0xC97u}, {355, 0, 0xA9Bu}, {384, 7, 0x155Au}, {354, 0, 0x56Au}, {355, 0, 0xB69u},
    {384, 5, 0x1752u}, {354, 0, 0xB52u}, {354, 0, 0xB25u}, {384, 4, 0x164Bu}, {354, 0, 0xA4Bu},
    {384, 8, 0x14ABu}, {354, 0, 0x2ADu}, {355, 0, 0x5ADu}, {384, 6, 0xB69u}, {355, 0, 0xDA9u},
    {354, 0, 0xD92u}, {384, 4, 0x1D25u}, {354, 0, 0xD25u}, {384, 10, 0x1A4Du}, {354, 0, 0xA56u},
    {354, 0, 0x2B6u}, {384, 6, 0x5B5u}, {355, 0, 0x6D5u}, {355, 0, 0xEA9u}, {384, 5, 0x1E92u},
    {354, 0, 0xE92u}, {354, 0, 0xD26u}, {383, 3, 0xA56u}, {355, 0, 0xA57u}, {384, 8, 0x14D6u},
    {354, 0, 0x35Au}, {355, 0, 0x6D5u}, {384, 5, 0x16C9u}, {354, 0, 0x749u}, {354, 0, 0x693u},
    {384, 4, 0x152Bu}, {354, 0, 0x52Bu}, {355, 0, 0xA5Bu}, {384, 2, 0x155Au}, {354, 0, 0x56Au},
    {385, 7, 0x1B55u}, {354, 0, 0xBA4u}, {354, 0, 0xB49u}, {384, 5, 0x1A93u}, {354, 0, 0xA95u},
    {354, 0, 0x52Du}, {384, 4, 0xAADu}, {355, 0, 0xAB5u}, {384, 9, 0x15AAu}, {354, 0, 0x5D2u},
    {355, 0, 0xDA5u}, {384, 6, 0x1D4Au}, {354, 0, 0xD4Au}, {354, 0, 0xC95u}, {384, 4, 0x152Eu},
    {354, 0, 0x556u}, {355, 0, 0xAB5u}, {384, 2, 0x15B2u}, {354, 0, 0x6D2u}, {384, 6, 0xEA5u},
    {354, 0, 0x725u}, {354, 0, 0x64Bu}, {384, 5, 0xC97u}, {355, 0, 0xCABu}, {354, 0, 0x55Au},
    {384, 3, 0xAD6u}, {355, 0, 0xB69u}, {384, 11, 0x1752u}, {354, 0, 0xB52u}, {354, 0, 0xB25u},
    {384, 6, 0x1A4Bu}, {354, 0, 0xA4Bu}, {354, 0, 0x4ABu}, {384, 5, 0x55Bu}, {355, 0, 0x5ADu},
    {355, 0, 0xB6Au}, {384, 2, 0x1B52u}, {354, 0, 0xD92u}, {384, 7, 0x1D25u}, {354, 0, 0xD25u},
    {354, 0, 0xA55u}, {384, 5, 0x14ADu}, {354, 0, 0x4B6u}, {355, 0, 0x5B5u}, {384, 3, 0xDAAu},
    {355, 0, 0xEC9u}, {384, 8, 0x1E92u}, {354, 0, 0xE92u}, {354, 0, 0xD26u}, {383, 6, 0xA56u},
    {355, 0, 0xA57u}, {354, 0, 0x556u}, {384, 4, 0x6D5u}, {355, 0, 0x755u}, {354, 0, 0x749u},
    {384, 3, 0xE93u}, {354, 0, 0x693u}, {384, 7, 0x152Bu}, {354, 0, 0x52Bu}, {355, 0, 0xA5Bu},
    {384, 5, 0x155Au}, {354, 0, 0x56Au}, {355, 0, 0xB65u}, {384, 4, 0x174Au}, {354, 0, 0xB4Au},
    {384, 8, 0x1A95u}, {354, 0, 0xA95u}, {354, 0, 0x52Du}, {384, 6, 0xAADu}, {355, 0, 0xAB5u},
    {354, 0, 0x5AAu}, {384, 4, 0xBA5u}, {355, 0, 0xDA5u}, {354, 0, 0xD4Au}, {384, 3, 0x1C95u},
    {354, 0, 0xC96u}, {384, 7, 0x194Eu}, {354, 0, 0x556u}, {355, 0, 0xAB5u}, {384, 5, 0x15B2u},
    {354, 0, 0x6D2u}, {355, 0, 0xEA5u}, {383, 4, 0xE4Au}, {354, 0, 0x68Bu}, {384, 8, 0xC97u},
    {354, 0, 0x4ABu}, {355, 0, 0x55Bu}, {384, 6, 0xAD6u}, {355, 0, 0xB6Au}, {354, 0, 0x752u},
    {384, 4, 0x1725u},
};

namespace {
constexpr int kStartYear = 1901;
const int kYearCount = int(sizeof(kLunarYears)/sizeof(kLunarYears[0]));
const QDate kBase(1901, 2, 19);
const char *kMonthNames[] = {"正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"};
const char *kDayNames[] = {"初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
                           "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
                           "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"};
}

QString LunarCalendar::describe(const QDate &date)
{
    if(!date.isValid()) return QString();
    int offset = int(kBase.daysTo(date));
    if(offset < 0) return QString();

    // 先定位农历年：逐年扣减整年天数。
    int idx = 0;
    while(idx < kYearCount && offset >= int(kLunarYears[idx].days)){
        offset -= int(kLunarYears[idx].days);
        ++idx;
    }
    if(idx >= kYearCount) return QString();

    const LunarYear &y = kLunarYears[idx];
    const int leap = int(y.leap);
    // 再定位月：bit i 对应表内第 i 个月（正月在 bit0），闰月紧跟其所属月。
    int slot = 0;
    for(int m = 1; m <= 12; ++m){
        const int len = (y.longMonths & (1u << slot)) ? 30 : 29;
        if(offset < len)
            return QStringLiteral("农历%1月%2").arg(kMonthNames[m-1]).arg(kDayNames[qBound(0, offset, 29)]);
        offset -= len;
        ++slot;
        if(leap == m){
            const int leapLen = (y.longMonths & (1u << slot)) ? 30 : 29;
            if(offset < leapLen)
                return QStringLiteral("农历闰%1月%2").arg(kMonthNames[m-1]).arg(kDayNames[qBound(0, offset, 29)]);
            offset -= leapLen;
            ++slot;
        }
    }
    return QString();
}
