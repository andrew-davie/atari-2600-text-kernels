// Each game state's .c file must also be placed
// into the SRC= of makefile

// Each state must include its own .h file
#include "state_00.h"
#include "text.h"
#include "franklin.h"

/**************************** State 00 ****************************/
// the text screen: kernel 0
void S00_Upper(void)
{
    textPack();
}

void S00_Lower(void)
{
    static bool set = false;
    if (!set) // not in Initialize: its frames time the TV type
    {
#if TEXT_FIXED
        textSet("32 column fixed  CDFJ+", franklin, true);
#else
        textSet("32 column proportional  CDFJ+", franklin, false);
#endif
        set = true;
        return; // the layout is this call's work: the rows are packed from the next
    }
    textUpdate();
}
