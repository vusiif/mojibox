#include "CurrencyNames.h"
#include "NoteCalcUnits.h"

#include <QHash>
#include <algorithm>
#include <iterator>

namespace currency {

namespace {

// The order is the one of the list: common currencies first, then by code.
constexpr CurrencyInfo table[] = {
    {"CNY", 2, "Chinese yuan", "人民币", "人民幣"},
    {"USD", 2, "US dollar", "美元", "美元"},
    {"EUR", 2, "Euro", "欧元", "歐元"},
    {"JPY", 0, "Japanese yen", "日元", "日圓"},
    {"HKD", 2, "Hong Kong dollar", "港币", "港幣"},
    {"TWD", 2, "New Taiwan dollar", "新台币", "新台幣"},
    {"GBP", 2, "British pound", "英镑", "英鎊"},
    {"KRW", 0, "South Korean won", "韩元", "韓元"},
    {"SGD", 2, "Singapore dollar", "新加坡元", "新加坡元"},
    {"MOP", 2, "Macanese pataca", "澳门元", "澳門元"},
    {"AUD", 2, "Australian dollar", "澳元", "澳元"},
    {"CAD", 2, "Canadian dollar", "加元", "加元"},
    {"CHF", 2, "Swiss franc", "瑞士法郎", "瑞士法郎"},
    {"NZD", 2, "New Zealand dollar", "新西兰元", "紐西蘭元"},
    {"THB", 2, "Thai baht", "泰铢", "泰銖"},
    {"MYR", 2, "Malaysian ringgit", "马来西亚林吉特", "馬來西亞令吉"},
    {"VND", 0, "Vietnamese dong", "越南盾", "越南盾"},
    {"IDR", 2, "Indonesian rupiah", "印尼盾", "印尼盾"},
    {"PHP", 2, "Philippine peso", "菲律宾比索", "菲律賓披索"},
    {"INR", 2, "Indian rupee", "印度卢比", "印度盧比"},
    {"RUB", 2, "Russian ruble", "俄罗斯卢布", "俄羅斯盧布"},
    {"AED", 2, "UAE dirham", "阿联酋迪拉姆", "阿聯迪拉姆"},
    {"AFN", 2, "Afghan afghani", "阿富汗尼", "阿富汗尼"},
    {"ALL", 2, "Albanian lek", "阿尔巴尼亚列克", "阿爾巴尼亞列克"},
    {"AMD", 2, "Armenian dram", "亚美尼亚德拉姆", "亞美尼亞德拉姆"},
    {"ANG", 2, "Netherlands Antillean guilder", "荷属安的列斯盾", "荷屬安地列斯盾"},
    {"AOA", 2, "Angolan kwanza", "安哥拉宽扎", "安哥拉寬扎"},
    {"ARS", 2, "Argentine peso", "阿根廷比索", "阿根廷披索"},
    {"AWG", 2, "Aruban florin", "阿鲁巴弗罗林", "阿魯巴弗羅林"},
    {"AZN", 2, "Azerbaijani manat", "阿塞拜疆马纳特", "亞塞拜然馬納特"},
    {"BAM", 2, "Bosnia-Herzegovina convertible mark", "波黑可兑换马克", "波赫可兌換馬克"},
    {"BBD", 2, "Barbadian dollar", "巴巴多斯元", "巴貝多元"},
    {"BDT", 2, "Bangladeshi taka", "孟加拉塔卡", "孟加拉塔卡"},
    {"BGN", 2, "Bulgarian lev", "保加利亚列弗", "保加利亞列弗"},
    {"BHD", 3, "Bahraini dinar", "巴林第纳尔", "巴林第納爾"},
    {"BIF", 0, "Burundian franc", "布隆迪法郎", "蒲隆地法郎"},
    {"BMD", 2, "Bermudian dollar", "百慕大元", "百慕達元"},
    {"BND", 2, "Brunei dollar", "文莱元", "汶萊元"},
    {"BOB", 2, "Bolivian boliviano", "玻利维亚诺", "玻利維亞諾"},
    {"BRL", 2, "Brazilian real", "巴西雷亚尔", "巴西里爾"},
    {"BSD", 2, "Bahamian dollar", "巴哈马元", "巴哈馬元"},
    {"BTN", 2, "Bhutanese ngultrum", "不丹努尔特鲁姆", "不丹努札姆"},
    {"BWP", 2, "Botswana pula", "博茨瓦纳普拉", "波札那普拉"},
    {"BYN", 2, "Belarusian ruble", "白俄罗斯卢布", "白俄羅斯盧布"},
    {"BZD", 2, "Belize dollar", "伯利兹元", "貝里斯元"},
    {"CDF", 2, "Congolese franc", "刚果法郎", "剛果法郎"},
    {"CLF", 4, "Chilean unit of account (UF)", "智利记账单位", "智利記帳單位"},
    {"CLP", 0, "Chilean peso", "智利比索", "智利披索"},
    {"CNH", 2, "Chinese yuan (offshore)", "离岸人民币", "離岸人民幣"},
    {"COP", 2, "Colombian peso", "哥伦比亚比索", "哥倫比亞披索"},
    {"CRC", 2, "Costa Rican colón", "哥斯达黎加科朗", "哥斯大黎加科朗"},
    {"CUP", 2, "Cuban peso", "古巴比索", "古巴披索"},
    {"CVE", 2, "Cape Verdean escudo", "佛得角埃斯库多", "維德角埃斯庫多"},
    {"CZK", 2, "Czech koruna", "捷克克朗", "捷克克朗"},
    {"DJF", 0, "Djiboutian franc", "吉布提法郎", "吉布地法郎"},
    {"DKK", 2, "Danish krone", "丹麦克朗", "丹麥克朗"},
    {"DOP", 2, "Dominican peso", "多米尼加比索", "多明尼加披索"},
    {"DZD", 2, "Algerian dinar", "阿尔及利亚第纳尔", "阿爾及利亞第納爾"},
    {"EGP", 2, "Egyptian pound", "埃及镑", "埃及鎊"},
    {"ERN", 2, "Eritrean nakfa", "厄立特里亚纳克法", "厄利垂亞納克法"},
    {"ETB", 2, "Ethiopian birr", "埃塞俄比亚比尔", "衣索比亞比爾"},
    {"FJD", 2, "Fijian dollar", "斐济元", "斐濟元"},
    {"FKP", 2, "Falkland Islands pound", "福克兰群岛镑", "福克蘭群島鎊"},
    {"FOK", 2, "Faroese króna", "法罗群岛克朗", "法羅群島克朗"},
    {"GEL", 2, "Georgian lari", "格鲁吉亚拉里", "喬治亞拉里"},
    {"GGP", 2, "Guernsey pound", "根西镑", "根西鎊"},
    {"GHS", 2, "Ghanaian cedi", "加纳塞地", "迦納塞地"},
    {"GIP", 2, "Gibraltar pound", "直布罗陀镑", "直布羅陀鎊"},
    {"GMD", 2, "Gambian dalasi", "冈比亚达拉西", "甘比亞達拉西"},
    {"GNF", 0, "Guinean franc", "几内亚法郎", "幾內亞法郎"},
    {"GTQ", 2, "Guatemalan quetzal", "危地马拉格查尔", "瓜地馬拉格查爾"},
    {"GYD", 2, "Guyanese dollar", "圭亚那元", "蓋亞那元"},
    {"HNL", 2, "Honduran lempira", "洪都拉斯伦皮拉", "宏都拉斯倫皮拉"},
    {"HRK", 2, "Croatian kuna (replaced by the euro)", "克罗地亚库纳（已改用欧元）", "克羅埃西亞庫納（已改用歐元）"},
    {"HTG", 2, "Haitian gourde", "海地古德", "海地古德"},
    {"HUF", 2, "Hungarian forint", "匈牙利福林", "匈牙利福林"},
    {"ILS", 2, "Israeli new shekel", "以色列新谢克尔", "以色列新謝克爾"},
    {"IMP", 2, "Manx pound", "马恩岛镑", "曼島鎊"},
    {"IQD", 3, "Iraqi dinar", "伊拉克第纳尔", "伊拉克第納爾"},
    {"IRR", 2, "Iranian rial", "伊朗里亚尔", "伊朗里亞爾"},
    {"ISK", 0, "Icelandic króna", "冰岛克朗", "冰島克朗"},
    {"JEP", 2, "Jersey pound", "泽西镑", "澤西鎊"},
    {"JMD", 2, "Jamaican dollar", "牙买加元", "牙買加元"},
    {"JOD", 3, "Jordanian dinar", "约旦第纳尔", "約旦第納爾"},
    {"KES", 2, "Kenyan shilling", "肯尼亚先令", "肯亞先令"},
    {"KGS", 2, "Kyrgyzstani som", "吉尔吉斯斯坦索姆", "吉爾吉斯索姆"},
    {"KHR", 2, "Cambodian riel", "柬埔寨瑞尔", "柬埔寨瑞爾"},
    {"KID", 2, "Kiribati dollar", "基里巴斯元", "吉里巴斯元"},
    {"KMF", 0, "Comorian franc", "科摩罗法郎", "葛摩法郎"},
    {"KWD", 3, "Kuwaiti dinar", "科威特第纳尔", "科威特第納爾"},
    {"KYD", 2, "Cayman Islands dollar", "开曼群岛元", "開曼群島元"},
    {"KZT", 2, "Kazakhstani tenge", "哈萨克斯坦坚戈", "哈薩克堅戈"},
    {"LAK", 2, "Lao kip", "老挝基普", "寮國基普"},
    {"LBP", 2, "Lebanese pound", "黎巴嫩镑", "黎巴嫩鎊"},
    {"LKR", 2, "Sri Lankan rupee", "斯里兰卡卢比", "斯里蘭卡盧比"},
    {"LRD", 2, "Liberian dollar", "利比里亚元", "賴比瑞亞元"},
    {"LSL", 2, "Lesotho loti", "莱索托洛蒂", "賴索托洛蒂"},
    {"LYD", 3, "Libyan dinar", "利比亚第纳尔", "利比亞第納爾"},
    {"MAD", 2, "Moroccan dirham", "摩洛哥迪拉姆", "摩洛哥迪拉姆"},
    {"MDL", 2, "Moldovan leu", "摩尔多瓦列伊", "摩爾多瓦列伊"},
    {"MGA", 2, "Malagasy ariary", "马达加斯加阿里亚里", "馬達加斯加阿里亞里"},
    {"MKD", 2, "Macedonian denar", "北马其顿第纳尔", "北馬其頓第納爾"},
    {"MMK", 2, "Myanmar kyat", "缅甸元", "緬甸元"},
    {"MNT", 2, "Mongolian tögrög", "蒙古图格里克", "蒙古圖格里克"},
    {"MRU", 2, "Mauritanian ouguiya", "毛里塔尼亚乌吉亚", "茅利塔尼亞烏吉亞"},
    {"MUR", 2, "Mauritian rupee", "毛里求斯卢比", "模里西斯盧比"},
    {"MVR", 2, "Maldivian rufiyaa", "马尔代夫拉菲亚", "馬爾地夫拉菲亞"},
    {"MWK", 2, "Malawian kwacha", "马拉维克瓦查", "馬拉威克瓦查"},
    {"MXN", 2, "Mexican peso", "墨西哥比索", "墨西哥披索"},
    {"MZN", 2, "Mozambican metical", "莫桑比克梅蒂卡尔", "莫三比克梅蒂卡爾"},
    {"NAD", 2, "Namibian dollar", "纳米比亚元", "納米比亞元"},
    {"NGN", 2, "Nigerian naira", "尼日利亚奈拉", "奈及利亞奈拉"},
    {"NIO", 2, "Nicaraguan córdoba", "尼加拉瓜科多巴", "尼加拉瓜科多巴"},
    {"NOK", 2, "Norwegian krone", "挪威克朗", "挪威克朗"},
    {"NPR", 2, "Nepalese rupee", "尼泊尔卢比", "尼泊爾盧比"},
    {"OMR", 3, "Omani rial", "阿曼里亚尔", "阿曼里亞爾"},
    {"PAB", 2, "Panamanian balboa", "巴拿马巴波亚", "巴拿馬巴波亞"},
    {"PEN", 2, "Peruvian sol", "秘鲁索尔", "秘魯索爾"},
    {"PGK", 2, "Papua New Guinean kina", "巴布亚新几内亚基那", "巴布亞紐幾內亞基那"},
    {"PKR", 2, "Pakistani rupee", "巴基斯坦卢比", "巴基斯坦盧比"},
    {"PLN", 2, "Polish złoty", "波兰兹罗提", "波蘭茲羅提"},
    {"PYG", 0, "Paraguayan guaraní", "巴拉圭瓜拉尼", "巴拉圭瓜拉尼"},
    {"QAR", 2, "Qatari riyal", "卡塔尔里亚尔", "卡達里亞爾"},
    {"RON", 2, "Romanian leu", "罗马尼亚列伊", "羅馬尼亞列伊"},
    {"RSD", 2, "Serbian dinar", "塞尔维亚第纳尔", "塞爾維亞第納爾"},
    {"RWF", 0, "Rwandan franc", "卢旺达法郎", "盧安達法郎"},
    {"SAR", 2, "Saudi riyal", "沙特里亚尔", "沙烏地里亞爾"},
    {"SBD", 2, "Solomon Islands dollar", "所罗门群岛元", "索羅門群島元"},
    {"SCR", 2, "Seychellois rupee", "塞舌尔卢比", "塞席爾盧比"},
    {"SDG", 2, "Sudanese pound", "苏丹镑", "蘇丹鎊"},
    {"SEK", 2, "Swedish krona", "瑞典克朗", "瑞典克朗"},
    {"SHP", 2, "Saint Helena pound", "圣赫勒拿镑", "聖赫勒拿鎊"},
    {"SLE", 2, "Sierra Leonean leone", "塞拉利昂利昂", "獅子山利昂"},
    {"SLL", 2, "Sierra Leonean leone (old)", "塞拉利昂旧利昂", "獅子山舊利昂"},
    {"SOS", 2, "Somali shilling", "索马里先令", "索馬利亞先令"},
    {"SRD", 2, "Surinamese dollar", "苏里南元", "蘇利南元"},
    {"SSP", 2, "South Sudanese pound", "南苏丹镑", "南蘇丹鎊"},
    {"STN", 2, "São Tomé and Príncipe dobra", "圣多美和普林西比多布拉", "聖多美普林西比多布拉"},
    {"SYP", 2, "Syrian pound", "叙利亚镑", "敘利亞鎊"},
    {"SZL", 2, "Eswatini lilangeni", "斯威士兰里兰吉尼", "史瓦帝尼里蘭吉尼"},
    {"TJS", 2, "Tajikistani somoni", "塔吉克斯坦索莫尼", "塔吉克索莫尼"},
    {"TMT", 2, "Turkmenistani manat", "土库曼斯坦马纳特", "土庫曼馬納特"},
    {"TND", 3, "Tunisian dinar", "突尼斯第纳尔", "突尼西亞第納爾"},
    {"TOP", 2, "Tongan paʻanga", "汤加潘加", "東加潘加"},
    {"TRY", 2, "Turkish lira", "土耳其里拉", "土耳其里拉"},
    {"TTD", 2, "Trinidad and Tobago dollar", "特立尼达和多巴哥元", "千里達及托巴哥元"},
    {"TVD", 2, "Tuvaluan dollar", "图瓦卢元", "吐瓦魯元"},
    {"TZS", 2, "Tanzanian shilling", "坦桑尼亚先令", "坦尚尼亞先令"},
    {"UAH", 2, "Ukrainian hryvnia", "乌克兰格里夫纳", "烏克蘭格里夫納"},
    {"UGX", 0, "Ugandan shilling", "乌干达先令", "烏干達先令"},
    {"UYU", 2, "Uruguayan peso", "乌拉圭比索", "烏拉圭披索"},
    {"UZS", 2, "Uzbekistani som", "乌兹别克斯坦苏姆", "烏茲別克索姆"},
    {"VES", 2, "Venezuelan bolívar", "委内瑞拉玻利瓦尔", "委內瑞拉玻利瓦"},
    {"VUV", 0, "Vanuatu vatu", "瓦努阿图瓦图", "萬那杜瓦圖"},
    {"WST", 2, "Samoan tālā", "萨摩亚塔拉", "薩摩亞塔拉"},
    {"XAF", 0, "Central African CFA franc", "中非法郎", "中非法郎"},
    {"XCD", 2, "East Caribbean dollar", "东加勒比元", "東加勒比元"},
    {"XCG", 2, "Caribbean guilder", "加勒比盾", "加勒比盾"},
    {"XDR", 2, "IMF special drawing rights", "国际货币基金组织特别提款权", "國際貨幣基金特別提款權"},
    {"XOF", 0, "West African CFA franc", "西非法郎", "西非法郎"},
    {"XPF", 0, "CFP franc", "太平洋法郎", "太平洋法郎"},
    {"YER", 2, "Yemeni rial", "也门里亚尔", "葉門里亞爾"},
    {"ZAR", 2, "South African rand", "南非兰特", "南非蘭特"},
    {"ZMW", 2, "Zambian kwacha", "赞比亚克瓦查", "尚比亞克瓦查"},
    {"ZWG", 2, "Zimbabwe gold", "津巴布韦金", "辛巴威金"},
    {"ZWL", 2, "Zimbabwean dollar (old)", "津巴布韦元（旧）", "辛巴威元（舊）"},
};

const QHash<QString, int>& positions() {
    static const QHash<QString, int> known = [] {
        QHash<QString, int> places;
        for (int i = 0; i < static_cast<int>(std::size(table)); ++i) places.insert(QString::fromLatin1(table[i].code), i);
        return places;
    }();
    return known;
}

// How well a currency fits the words, from 0 for the best; -1 if it does not.
int distance(const QString& code, const QString& query, const QStringList& words) {
    QStringList aliases = notecalc::UnitRegistry::currencyAliases(code);
    QStringList names;
    if (const auto* info = CurrencyNames::find(code))
        names = {QString::fromUtf8(info->en), QString::fromUtf8(info->zhCN), QString::fromUtf8(info->zhTW)};
    const QString all = (QStringList(code) + aliases + names).join(QLatin1Char('\n'));
    for (const auto& word : words)
        if (!all.contains(word, Qt::CaseInsensitive)) return -1;
    if (code.compare(query, Qt::CaseInsensitive) == 0) return 0;
    if (aliases.contains(query, Qt::CaseInsensitive) || names.contains(query, Qt::CaseInsensitive)) return 1;
    if (code.startsWith(query, Qt::CaseInsensitive)) return 2;
    if (std::ranges::any_of(names, [&query](const QString& name) { return name.startsWith(query, Qt::CaseInsensitive); })) return 3;
    return 4;
}

} // namespace

const CurrencyInfo* CurrencyNames::find(const QString& code) {
    const int place = positions().value(code, -1);
    return place < 0 ? nullptr : &table[place];
}

QString CurrencyNames::name(const QString& code, const QString& locale) {
    const auto* info = find(code);
    if (!info) return {};
    return QString::fromUtf8(locale == QLatin1String("zh_CN") ? info->zhCN : locale == QLatin1String("zh_TW") ? info->zhTW : info->en);
}

int CurrencyNames::decimals(const QString& code) {
    const auto* info = find(code);
    return info ? info->decimals : 2;
}

QStringList CurrencyNames::sorted(QStringList codes) {
    const int last = static_cast<int>(std::size(table));
    std::ranges::sort(codes, [last](const QString& a, const QString& b) {
        const int first = positions().value(a, last), second = positions().value(b, last);
        return first != second ? first < second : a < b;
    });
    return codes;
}

QStringList CurrencyNames::search(const QStringList& codes, const QString& query) {
    const QString wanted = query.simplified();
    const QStringList ordered = sorted(codes);
    if (wanted.isEmpty()) return ordered;
    const QStringList words = wanted.split(QLatin1Char(' '));
    QStringList byDistance[5];
    for (const auto& code : ordered)
        if (const int place = distance(code, wanted, words); place >= 0) byDistance[place] << code;
    QStringList found;
    for (const auto& group : byDistance) found << group;
    return found;
}

} // namespace currency
