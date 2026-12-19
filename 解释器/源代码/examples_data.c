#include "mesa.h"

#include <stddef.h>

/* The four worksheet examples are embedded as C string literals, so the
 * terminal UI and the .app bundle need no external resource files. */
const MesaExample MESA_EXAMPLES[4] = {
    {
        .file = "budget.mesa",
        .title = "بجٹ",
        .source =
            "# میسا بجٹ — رقم، اوسط اور خلیوں پر بنیادی حساب\n"
            "A1 = \"شے\"\n"
            "B1 = \"لاگت\"\n"
            "A2 = \"ڈومین\"\n"
            "B2 = 12\n"
            "A3 = \"ہوسٹنگ\"\n"
            "B3 = 48\n"
            "A4 = \"فونٹس\"\n"
            "B4 = 9\n"
            "A5 = \"ذیلی میزان\"\n"
            "B5 = رقم(B2:B4)\n"
            "A6 = \"اوسط\"\n"
            "B6 = اوسط(B2:B4)\n"
            "A7 = \"ٹیکس\"\n"
            "B7 = B5 * 0.08\n"
            "A8 = \"کل\"\n"
            "B8 = B5 + B7\n"
            "دکھائیں B8\n"
            "گرڈ\n",
    },
    {
        .file = "grades.mesa",
        .title = "نمبرات",
        .source =
            "# میسا نمبرات — اگر، کم، زیادہ اور گنتی ایک رینج پر\n"
            "A1 = \"طالب علم\"\n"
            "B1 = \"نمبر\"\n"
            "A2 = \"عکس\"\n"
            "B2 = 92\n"
            "A3 = \"نور\"\n"
            "B3 = 78\n"
            "A4 = \"پاکس\"\n"
            "B4 = 85\n"
            "A5 = \"اوسط\"\n"
            "B5 = اوسط(B2:B4)\n"
            "A6 = \"بلند\"\n"
            "B6 = زیادہ(B2:B4)\n"
            "A7 = \"پست\"\n"
            "B7 = کم(B2:B4)\n"
            "A8 = \"گنتی\"\n"
            "B8 = گنتی(B2:B4)\n"
            "C1 = \"عکس کا فیصلہ\"\n"
            "C2 = اگر(B2 >= 90, \"بہترین\", \"اچھا\")\n"
            "دکھائیں B5\n"
            "دکھائیں C2\n"
            "گرڈ\n",
    },
    {
        .file = "chain.mesa",
        .title = "سلسلہ",
        .source =
            "# میسا انحصار کا سلسلہ — گراف حوالوں کو طلب پر حل کرتا ہے\n"
            "A1 = 5\n"
            "A2 = A1 * 2\n"
            "A3 = A2 + A1\n"
            "A4 = A3 / 3\n"
            "B1 = \"سلسلہ نتیجہ\"\n"
            "B2 = اگر(A4 >= 10, \"زیادہ\", \"کم\")\n"
            "دکھائیں A4\n"
            "دکھائیں B2\n"
            "گرڈ\n",
    },
    {
        .file = "cycle.mesa",
        .title = "دائرہ",
        .source =
            "# دائرہ وار حوالہ — سطر نمبر کے ساتھ میسا خرابی متوقع ہے\n"
            "A1 = B1 + 1\n"
            "B1 = A1 + 1\n"
            "دکھائیں A1\n"
            "گرڈ\n",
    },
};

const size_t MESA_EXAMPLE_COUNT = 4;
