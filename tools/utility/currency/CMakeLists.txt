# The rates and the currency aliases are those of the Note Calculator.
toolbox_add_tool(
    LOGIC CurrencyLogic
    LOGIC_SOURCES CurrencyNames.h CurrencyNames.cpp CurrencyMath.h CurrencyMath.cpp CurrencyState.h CurrencyState.cpp
    LOGIC_LIBS NoteCalcLogic
    UI ToolCurrency
    UI_SOURCES CurrencyChooser.h CurrencyChooser.cpp CurrencyPage.h CurrencyPage.cpp
)
