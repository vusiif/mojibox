#ifndef ELAWORKSPACE_ELAWIDGETTOOLS_ELAWIDGETTOOLSDEF_H_
#define ELAWORKSPACE_ELAWIDGETTOOLS_ELAWIDGETTOOLSDEF_H_
#include <QObject>

#include "ElaPropertyMacro.h"
#include "ElaWidgetToolsExport.h"
#define ElaDefVersion "2.0.3"

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
#define Q_BEGIN_ENUM_CREATE(CLASS) \
    namespace CLASS                \
    {                              \
    Q_NAMESPACE_EXPORT(ELA_EXPORT)

#define Q_END_ENUM_CREATE(CLASS) }

#define Q_ENUM_CREATE(CLASS) Q_ENUM_NS(CLASS)
#else
#define Q_BEGIN_ENUM_CREATE(CLASS)          \
    class ELA_EXPORT CLASS : public QObject \
    {                                       \
        Q_OBJECT                            \
    public:

#define Q_END_ENUM_CREATE(CLASS) \
    }                            \
    ;

#define Q_ENUM_CREATE(CLASS) Q_ENUM(CLASS)
#endif

Q_BEGIN_ENUM_CREATE(ElaApplicationType)
enum WindowDisplayMode
{
    Normal = 0x0000,
    ElaMica = 0x0001,
#if defined(Q_OS_WIN)
    Mica = 0x0002,
    MicaAlt = 0x0003,
    Acrylic = 0x0004,
    DWMBlur = 0x0005,
#endif
};
Q_ENUM_CREATE(WindowDisplayMode)
Q_END_ENUM_CREATE(ElaApplicationType)

Q_BEGIN_ENUM_CREATE(ElaThemeType)
enum ThemeMode
{
    Light = 0x0000,
    Dark = 0x0001,
};
Q_ENUM_CREATE(ThemeMode)

enum ThemeColor
{
    ScrollBarHandle,
    ToggleSwitchNoToggledCenter,
    WindowBase,
    WindowCentralStackBase,
    PrimaryNormal,
    PrimaryHover,
    PrimaryPress,
    PopupBorder,
    PopupBorderHover,
    PopupBase,
    PopupHover,
    DialogBase,
    DialogLayoutArea,
    BasicText,
    BasicTextInvert,
    BasicDetailsText,
    BasicTextNoFocus,
    BasicTextDisable,
    BasicTextPress,
    BasicTextCategory,
    BasicBorder,
    BasicBorderDeep,
    BasicBorderHover,
    BasicBase,
    BasicBaseDeep,
    BasicDisable,
    BasicHover,
    BasicPress,
    BasicSelectedHover,
    BasicBaseLine,
    BasicHemline,
    BasicIndicator,
    BasicChute,
    BasicAlternating,
    BasicBaseAlpha,
    BasicBaseDeepAlpha,
    BasicHoverAlpha,
    BasicPressAlpha,
    BasicSelectedAlpha,
    BasicSelectedHoverAlpha,
    StatusDanger,
    Win10BorderActive,
    Win10BorderInactive
};
Q_ENUM_CREATE(ThemeColor)
Q_END_ENUM_CREATE(ElaThemeType)

Q_BEGIN_ENUM_CREATE(ElaAppBarType)
enum ButtonType
{
    NoneButtonHint = 0x0000,
    RouteBackButtonHint = 0x0001,
    RouteForwardButtonHint = 0x0002,
    NavigationButtonHint = 0x0004,
    StayTopButtonHint = 0x0008,
    ThemeChangeButtonHint = 0x0010,
    MinimizeButtonHint = 0x00020,
    MaximizeButtonHint = 0x0040,
    CloseButtonHint = 0x0080,
};
Q_ENUM_CREATE(ButtonType)
Q_DECLARE_FLAGS(ButtonFlags, ButtonType)

enum CustomArea
{
    LeftArea = 0x0000,
    MiddleArea = 0x0001,
    RightArea = 0x0002,
};
Q_ENUM_CREATE(CustomArea)

enum WMMouseActionType
{
    WMLBUTTONDOWN = 0x0001,
    WMLBUTTONUP = 0x0002,
    WMLBUTTONDBLCLK = 0x0004,
    WMNCLBUTTONDOWN = 0x0008,
};
Q_ENUM_CREATE(WMMouseActionType)
Q_DECLARE_FLAGS(WMMouseActionTypes, WMMouseActionType)
Q_END_ENUM_CREATE(ElaAppBarType)
Q_DECLARE_OPERATORS_FOR_FLAGS(ElaAppBarType::ButtonFlags)
Q_DECLARE_OPERATORS_FOR_FLAGS(ElaAppBarType::WMMouseActionTypes)

Q_BEGIN_ENUM_CREATE(ElaTextType)
enum TextStyle
{
    NoStyle = 0x0000,
    Caption = 0x0001,
    Body = 0x0002,
    BodyStrong = 0x0003,
    Subtitle = 0x0004,
    Title = 0x0005,
    TitleLarge = 0x0006,
    Display = 0x0007,
};
Q_ENUM_CREATE(TextStyle)
Q_END_ENUM_CREATE(ElaTextType)

Q_BEGIN_ENUM_CREATE(ElaNavigationType)
enum NodeResult
{
    Success = 0x0000,
    TargetNodeInvalid = 0x0001,
    TargetNodeTypeError = 0x0002,
    TargetNodeDepthLimit = 0x0003,
    PageInvalid = 0x0004,
    FooterUpperLimit = 0x0005,
};
Q_ENUM_CREATE(NodeResult)

enum NavigationDisplayMode
{
    Auto = 0x0000,
    Minimal = 0x0001,
    Compact = 0x0002,
    Maximal = 0x0003,
};
Q_ENUM_CREATE(NavigationDisplayMode)

enum NavigationNodeType
{
    PageNode = 0x0000,
    FooterNode = 0x0001,
    CategoryNode = 0x0002
};
Q_ENUM_CREATE(NavigationNodeType)
Q_END_ENUM_CREATE(ElaNavigationType)

Q_BEGIN_ENUM_CREATE(ElaActionCommanderType)
enum CommanderState
{
    UndoValid = 0x0000,
    UndoInvalid = 0x0001,
    RedoValid = 0x0002,
    RedoInvalid = 0x0003,
};
Q_ENUM_CREATE(CommanderState)
Q_END_ENUM_CREATE(ElaActionCommanderType)

Q_BEGIN_ENUM_CREATE(ElaEventBusType)
enum EventBusReturnType
{
    Success = 0x0000,
    EventInvalid = 0x0001,
    EventNameInvalid = 0x0002,

};
Q_ENUM_CREATE(EventBusReturnType)
Q_END_ENUM_CREATE(ElaEventBusType)

Q_BEGIN_ENUM_CREATE(ElaCardPixType)
enum PixMode
{
    Default = 0x0000,
    RoundedRect = 0x0001,
    Ellipse = 0x0002,
};
Q_ENUM_CREATE(PixMode)
Q_END_ENUM_CREATE(ElaCardPixType)

Q_BEGIN_ENUM_CREATE(ElaGraphicsSceneType)
enum SceneMode
{
    Default = 0x0000,
    DragMove = 0x0001,
    MultiSelect = 0x0002,
    ItemLink = 0x0003,
};
Q_ENUM_CREATE(SceneMode)
Q_END_ENUM_CREATE(ElaGraphicsSceneType)

Q_BEGIN_ENUM_CREATE(ElaMessageBarType)
enum PositionPolicy
{
    Top = 0x0000,
    Left = 0x0001,
    Bottom = 0x0002,
    Right = 0x0003,
    TopRight = 0x0004,
    TopLeft = 0x0005,
    BottomRight = 0x0006,
    BottomLeft = 0x0007,
};
Q_ENUM_CREATE(PositionPolicy)

enum MessageMode
{
    Success = 0x0000,
    Warning = 0x0001,
    Information = 0x0002,
    Error = 0x0003,
};
Q_ENUM_CREATE(MessageMode)
Q_END_ENUM_CREATE(ElaMessageBarType)

Q_BEGIN_ENUM_CREATE(ElaProgressRingType)
enum ValueDisplayMode
{
    Actual = 0x0000,
    Percent = 0x0001,
};
Q_ENUM_CREATE(ValueDisplayMode)
Q_END_ENUM_CREATE(ElaProgressRingType)

Q_BEGIN_ENUM_CREATE(ElaWindowType)
enum StackSwitchMode
{
    None = 0x0000,
    Popup = 0x0001,
    Scale = 0x0002,
    Flip = 0x0003,
    Blur = 0x0004,
};
Q_ENUM_CREATE(StackSwitchMode)

enum PaintMode
{
    Normal = 0x0000,
    Pixmap = 0x0001,
    Movie = 0x0002,
};
Q_ENUM_CREATE(PaintMode)
Q_END_ENUM_CREATE(ElaWindowType)

Q_BEGIN_ENUM_CREATE(ElaSpinBoxType)
enum ButtonMode
{
    Inline = 0x0000,
    Compact = 0x0001,
    Side = 0x0002,
    PMSide = 0x0003,
};
Q_ENUM_CREATE(ButtonMode)
Q_END_ENUM_CREATE(ElaSpinBoxType)

Q_BEGIN_ENUM_CREATE(ElaIconType)
enum IconName
{
    // Written by scripts/Build-Icon-Font.py from third_party/FluentIcons/icons.txt.
    None = 0x0,
    Broom = 0xe800,
    AngleDown = 0xe832,
    AngleRight = 0xe833,
    AnglesLeft = 0xe834,
    AnglesDown = 0xe835,
    AnglesUp = 0xe836,
    AnglesRight = 0xe837,
    AngleUp = 0xe839,
    AngleLeft = 0xe83f,
    ArrowDown = 0xe842,
    ArrowDownArrowUp = 0xe845,
    ArrowDownAZ = 0xe846,
    ArrowDownToLine = 0xe855,
    ArrowLeft = 0xe85b,
    ArrowLeftToLine = 0xe863,
    ArrowRight = 0xe865,
    ArrowRightToLine = 0xe86f,
    ArrowRotateLeft = 0xe870,
    ArrowRotateRight = 0xe871,
    ArrowsRotate = 0xe87e,
    ArrowUp = 0xe896,
    ArrowUpToLine = 0xe8af,
    Bars = 0xe8e9,
    BracketsCurly = 0xe987,
    Calculator = 0xe9da,
    CalendarClock = 0xe9e4,
    CameraRetro = 0xe9f7,
    CalendarRange = 0xe9fc,
    CaretDown = 0xea1c,
    CaretUp = 0xea1f,
    Check = 0xea6c,
    ChevronDown = 0xea83,
    ChevronLeft = 0xea84,
    ChevronRight = 0xea85,
    CircleQuestion = 0xeaea,
    ClockRotateLeft = 0xeb25,
    Code = 0xeb5c,
    Copy = 0xeba9,
    Dash = 0xebcf,
    DeleteLeft = 0xebd3,
    DiagramCells = 0xebd9,
    Dice = 0xebf1,
    DiceD6 = 0xebf3,
    Eye = 0xec66,
    EyeDropper = 0xec67,
    EyeSlash = 0xec6d,
    FilePdf = 0xed17,
    FileZipper = 0xed2f,
    FloppyDisk = 0xed59,
    Folder = 0xed65,
    FolderOpen = 0xed73,
    FolderTree = 0xed76,
    FontCase = 0xed7c,
    Function = 0xed8a,
    Gear = 0xeda9,
    GearComplex = 0xedab,
    Ghost = 0xedb0,
    Glasses = 0xedb9,
    Grid2 = 0xedcf,
    House = 0xee82,
    Image = 0xeeb5,
    KnifeKitchen = 0xeef4,
    Language = 0xef02,
    Link = 0xef34,
    ListTree = 0xef43,
    ListUl = 0xef44,
    LocationArrow = 0xef48,
    LocationDot = 0xef4d,
    MagnifyingGlass = 0xef68,
    Microchip = 0xefc0,
    Microphone = 0xefc2,
    Minus = 0xefcb,
    MoneyBillTransfer = 0xefdd,
    MoonStars = 0xefed,
    ObjectGroup = 0xf022,
    Palette = 0xf04f,
    Paste = 0xf062,
    Pause = 0xf063,
    Pen = 0xf06f,
    Pencil = 0xf070,
    Play = 0xf10d,
    Plus = 0xf116,
    PuzzlePiece = 0xf137,
    RightLeft = 0xf173,
    RotateLeft = 0xf18b,
    RotateRight = 0xf18d,
    ShieldCheck = 0xf1e4,
    ShieldHalved = 0xf1e8,
    Shuffle = 0xf201,
    Sparkles = 0xf24d,
    Square = 0xf25e,
    SquareRootVariable = 0xf2b6,
    SunBright = 0xf2ff,
    TableCells = 0xf317,
    Thumbtack = 0xf35b,
    Trash = 0xf3a1,
    TrashCan = 0xf3a3,
    UpDownLeftRight = 0xf404,
    UpRightFromSquare = 0xf40d,
    WandMagicSparkles = 0xf48e,
    WindowRestore = 0xf4bf,
    Wrench = 0xf4cb,
    Xmark = 0xf4ce,
};
Q_ENUM_CREATE(IconName)
Q_END_ENUM_CREATE(ElaIconType)
#endif // ELAWORKSPACE_ELAWIDGETTOOLS_ELAWIDGETTOOLSDEF_H_
