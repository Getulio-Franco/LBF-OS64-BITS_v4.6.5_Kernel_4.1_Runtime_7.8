/* ============================================================================
   GUI.H — MOTOR DE COMPONENTES VISUAIS  (v4.2)
   LBF-OS64  |  Ring 3
   
   ---------------------------------------------------------------------------
   NOVIDADES v4.2
   
   [1] GESTAO DE JANELA. TForm ganha estado (normal/minimizado/maximizado),
       geometria de restauro e permissoes por botao. A barra de titulo passa
       a ter tres botoes desenhados: [_] [□] [x].
       
       IMPORTANTE: os apps desenham num buffer de tamanho FIXO. Maximizar
       NAO muda Width/Height do form — muda o estado e a posicao, e cabe ao
       compositor (Explorer) escalar o blit. Assim nenhum app precisa de
       saber que foi maximizado.
   
   [2] HIT-TEST CENTRAL. gui_form_titlebar_hit() devolve qual botao foi
       atingido. O wm.c deixa de ter coordenadas hardcoded do [X].
   
   [3] LABELS COM COR. PROP_FONT_COLOR e fundo opcional. Color=0 mantem
       transparencia, portanto todo o codigo existente fica igual.
   
   [4] TYPE_FORM DEFINIDO. gui_create_form nao atribuia Control.Type, o
       que fazia as propriedades de form cairem no caso errado.
   
   ---------------------------------------------------------------------------
   HIERARQUIA
   
     TObject -> TComponent -> TControl
                                |
                    +-----------+-----------+
                    |                       |
             TGraphicControl          TWinControl
                    |                       |
              TLabel, TImage        TForm, TButton, TEdit, TMemo,
                                    TPanel, TCheckBox, TRadioButton,
                                    TComboBox, TComboBoxEx, TScrollBar,
                                    TListView, TStringGrid,
                                    TWebImage, TWebPage
   ============================================================================ */

#ifndef GUI_H
#define GUI_H

#include <stdint.h>
#include <stdbool.h>

/* ============================================================================
   [1] TIPOS DE COMPONENTE
============================================================================ */

#define TYPE_CONTROL      0
#define TYPE_BUTTON       1
#define TYPE_EDIT         2
#define TYPE_PANEL        3
#define TYPE_CHECKBOX     4
#define TYPE_RADIOBUTTON  5
#define TYPE_MEMO         6
#define TYPE_LABEL        7
#define TYPE_COMBOBOX     8
#define TYPE_IMAGE        9
#define TYPE_FORM        10
#define TYPE_SCROLLBAR   11
#define TYPE_LISTVIEW    12
#define TYPE_TREEVIEW    13
#define TYPE_WEBIMAGE    14
#define TYPE_WEBPAGE     15
#define TYPE_STRINGGRID  16
#define TYPE_COMBOBOX_EX 17

/* ============================================================================
   [2] MODELO DE DOCUMENTO WEB
   
   O engine precisa destas definicoes para renderizar TWebPage.
============================================================================ */

#define WEB_STYLE_TEXT   0
#define WEB_STYLE_TITLE  1
#define WEB_STYLE_LINK   2
#define WEB_STYLE_IMG    3

typedef struct {
    char    text[128];
    uint8_t style;        /* WEB_STYLE_* */
    int     link_id;      /* indice em WebLink[], -1 se nao for link */
    int     img_slot;     /* indice em WebImgSlot[], -1 se nao houver */
} WebLine;

typedef struct {
    char url[160];
} WebLink;

typedef struct {
    char      url[160];
    uint32_t* px;         /* pixels 0xAARRGGBB */
    int       w, h;
    bool      loaded;
} WebImgSlot;

typedef struct WebDoc {
    WebLine*    lines;
    int         lc;
    int         lc_allocated;

    WebLink*    links;
    int         kc;
    int         kc_allocated;

    WebImgSlot* imgs;
    int         ic;
    int         ic_allocated;

    int         total_h;
} WebDoc;

/* ============================================================================
   [3] PROPRIEDADES GENERICAS
============================================================================ */

typedef enum {
    PROP_LEFT = 0,
    PROP_TOP,             /* 1 */
    PROP_WIDTH,           /* 2 */
    PROP_HEIGHT,          /* 3 */
    PROP_VISIBLE,         /* 4 */
    PROP_CAPTION,         /* 5 */
    PROP_COLOR,           /* 6  fundo */
    PROP_ADD_ITEM,        /* 7 */
    PROP_SET_FOCUS,       /* 8 */
    PROP_STATE,           /* 9 */
    PROP_SCROLL_Y,        /* 10 */
    PROP_ITEM_INDEX,      /* 11 */
    PROP_READONLY,        /* 12 */
    PROP_ENABLED,         /* 13 */
    PROP_EDIT_CELL,       /* 14 */
    PROP_EDIT_TEXT,       /* 15 */
    PROP_COL_WIDTH,       /* 16 */
    PROP_ROW_HEIGHT,      /* 17 */
    PROP_SELECTED_CELL,   /* 18 */
    PROP_SCROLL_X,        /* 19 */
    PROP_SORT,            /* 20 */
    PROP_DROPDOWN,        /* 21 */

    /* --- v4.2: gestao de janela --- */
    PROP_WINDOW_STATE,    /* 22  0=normal 1=minimizado 2=maximizado */
    PROP_MINIMIZE,        /* 23  accao */
    PROP_MAXIMIZE,        /* 24  accao: alterna maximizado/normal */
    PROP_RESTORE,         /* 25  accao */

    /* --- v4.2: cor de texto (labels e outros) --- */
    PROP_FONT_COLOR       /* 26  0 = preto padrao */
} TGUIProperty;

/* ============================================================================
   [4] EVENTOS
============================================================================ */

typedef enum {
    EVENT_NONE,
    EVENT_FOCUS_GAINED,
    EVENT_FOCUS_LOST,
    EVENT_MOUSE_DOWN,
    EVENT_MOUSE_MOVE,
    EVENT_MOUSE_UP,
    EVENT_KEY_PRESS
} TEventType;

typedef struct {
    TEventType type;
    uint64_t   form_handle;
    int        mouseX;
    int        mouseY;
    char       key;
} TEvent;

/* ============================================================================
   [5] ESTILOS E ESTADOS
============================================================================ */

typedef enum { bsNone, bsSingle, bsSizeable, bsDialog } TBorderStyle;
typedef enum { wsNormal, wsMinimized, wsMaximized }     TWindowState;

/* Codigos devolvidos por gui_form_titlebar_hit */
#define GUI_TB_NADA        0
#define GUI_TB_MINIMIZAR   1
#define GUI_TB_MAXIMIZAR   2
#define GUI_TB_FECHAR      3

/* Geometria dos botoes da barra de titulo (coordenadas locais ao form) */
#define GUI_TB_BTN_W      16
#define GUI_TB_BTN_H      16
#define GUI_TB_BTN_GAP     2
#define GUI_TB_BTN_TOP     6
#define GUI_TB_RIGHT_PAD   6
#define GUI_TB_ALTURA     25   /* altura total da faixa de titulo */

typedef struct {
    uint32_t Color;
    int      Size;
    char     Name[32];
} TFont;

/* ============================================================================
   [6] BASE: TObject / TComponent / TControl
============================================================================ */

typedef struct { uint32_t InstanceSize; } TObject;
typedef struct { TObject Object; void* Owner; } TComponent;

struct TWinControl;

typedef struct TControl {
    TComponent Component;
    char  Name[32];
    char  Caption[64];
    int   Type;
    int   Left, Top, Width, Height;
    bool  Enabled;
    bool  Visible;
    int   State;              /* 0=Normal 1=Hover 2=Pressed */
    TFont Font;
    uint32_t Color;           /* fundo; 0 = transparente em labels */
    uint32_t FontColor;       /* [v4.2] 0 = preto padrao */
    struct TWinControl* Parent;
    bool  IsSelected;

    void (*OnPaint)(void* sender);
    void (*OnClick)(void* sender);
    void (*OnMouseMove)(void* sender, int x, int y);
} TControl;

typedef struct { TControl Control; } TGraphicControl;

typedef struct TWinControl {
    TControl Control;
    int   TabOrder;
    bool  Focused;
    bool  Draggable;
    void (*OnEnter)(void* sender);
    void (*OnExit)(void* sender);
    void (*OnKeyPress)(void* sender, char key);
} TWinControl;

/* ============================================================================
   [7] TFORM — com gestao de janela (v4.2)
============================================================================ */

typedef struct TForm {
    TWinControl   Win;
    TBorderStyle  BorderStyle;
    TWindowState  WindowState;
    int           Layer;
    void*         Icon;
    int           OwnerPID;
    bool          IsDragging;
    int           DragOffsetX;
    int           DragOffsetY;
    struct TControl* Controls[100];
    int           ControlCount;
    bool          ActiveFocus;

    /* forms modais */
    struct TForm* ParentForm;
    int           ModalResult;      /* 0=nenhum 1=OK 2=Cancel */
    bool          IsModal;

    /* --- v4.2: gestao de janela ---
       Guardam a geometria NORMAL para poder restaurar depois de maximizar.
       Width/Height NAO mudam ao maximizar: o buffer do app tem tamanho
       fixo e quem escala e o compositor. */
    int  RestoreLeft;
    int  RestoreTop;
    int  RestoreWidth;
    int  RestoreHeight;
    bool CanMinimize;               /* mostra o botao [_] */
    bool CanMaximize;               /* mostra o botao [□] */
    bool GeometrySaved;             /* ja guardou a geometria normal */
} TForm;

/* ============================================================================
   [8] COMPONENTES
============================================================================ */

typedef struct { TWinControl Win; char* Caption; } TButton;

typedef struct {
    TWinControl Win;
    char* Text;
    int   CursorPos;
    int   MaxLength;
    int   SelStart;      /* -1 = sem selecao */
    int   ScrollX;       /* primeiro caractere visivel */
} TEdit;

typedef struct {
    TWinControl Win;
    char*  TextPointer;
    char** Lines;
    int    LineCount;
    int    MaxLength;
    int    ScrollY;
    int    CursorPos;    /* indice absoluto no buffer */
    int    SelStart;     /* -1 = sem selecao */
} TMemo;

typedef struct {
    TGraphicControl Graphic;
    uint32_t FontColor;
    int      FontSize;
    bool     Transparent;
} TLabel;

typedef struct {
    TGraphicControl Graphic;
    uint32_t* Pixels;
    int  PixW, PixH;
    bool Stretch;        /* true = estica p/ caber; false = tamanho natural */
    bool PixOwned;
} TImage;

typedef struct {
    TWinControl Win;
    uint32_t* Pixels;
    int PixW, PixH;
} TWebImage;

typedef struct {
    TWinControl Win;
    WebDoc* Doc;
    int ScrollY;
    struct TGUIControl* VScrollBar;
} TWebPage;

typedef struct { TWinControl Win; bool Checked; } TCheckBox;
typedef struct { TWinControl Win; bool Checked; int GroupIndex; } TRadioButton;

typedef struct {
    TWinControl Win;
    char Items[8][16];
    int  ItemCount;
    int  ItemIndex;
    bool DroppedDown;
} TComboBox;

typedef struct {
    TWinControl Win;
    char Items[8][16];
    int  ItemCount;
    int  ItemIndex;
    bool DroppedDown;    /* true = popup aberto */
} TComboBoxEx;

typedef struct { TWinControl Win; int BevelWidth; } TPanel;

typedef enum { sbVertical, sbHorizontal } TScrollOrientation;

typedef struct {
    TWinControl Win;
    int Min, Max, Position, PageSize;
    TScrollOrientation Orientation;
} TScrollBar;

typedef struct {
    char     Name[64];
    uint32_t Size;
    uint8_t  Attributes;
    int      IconIndex;
} TListViewItem;

typedef struct {
    TWinControl Win;
    TListViewItem* Items;
    int ItemCount;
    int ItemIndex;
    int ScrollY;
} TListView;

typedef struct {
    TWinControl Win;
    int   RowCount, ColCount;
    int   FixedRows, FixedCols;
    int   DefaultColWidth, DefaultRowHeight;
    int   ScrollX, ScrollY;
    char*** Cells;
    int   SelectedRow, SelectedCol;
    bool  ReadOnly;
    int   EditRow, EditCol;
    char* EditText;
    int   ColWidths[16];
    int   SortColumn, SortDirection;
    uint32_t* Pixels;
} TStringGrid;

/* ============================================================================
   [9] PROTOTIPOS — infra-estrutura
============================================================================ */

void gui_get_abs_pos(TControl* ctrl, int* x, int* y);
void gui_render_control(TControl* ctrl);
void draw_sunken_border(int x, int y, int w, int h);
void gui_draw_raised_border(int x, int y, int w, int h);
void draw_selection_handles(int x, int y, int w, int h);

void gui_add_to_parent(TWinControl* parent, TControl* child);
void gui_remove_from_parent(TWinControl* parent, TControl* child);

void    gui_set_prop(void* control_ptr, TGUIProperty prop, uint64_t value);
int64_t gui_get_prop(void* control_ptr, TGUIProperty prop);
void    gui_set_prop_string(void* control_ptr, TGUIProperty prop,
                            uint64_t str_ptr, int extra_val);
void    gui_render(uint64_t form_ptr);

uint64_t gui_pop_event(void);
void     gui_push_event(uint64_t event_id);

extern void gui_process_hover(TForm* form, int x, int y);
extern void gui_process_release(TForm* form, int x, int y);
extern void gui_process_press(TForm* form, int x, int y);
extern void gui_process_key(TForm* form, char key);

extern TControl* g_focused_control;

/* ============================================================================
   [10] PROTOTIPOS — construtores
============================================================================ */

TForm*        gui_create_form(char* name, char* caption, int pid);
TForm*        gui_create_window(const char* name, const char* caption,
                                int x, int y, int w, int h);
TButton*      gui_create_button(TWinControl* parent, char* name, char* caption);
TEdit*        gui_create_edit(TWinControl* parent, char* name);
TCheckBox*    gui_create_checkbox(TWinControl* parent, char* name, char* caption);
TRadioButton* gui_create_radiobutton(TWinControl* parent, char* name, char* caption);
TRadioButton* gui_create_radio(TWinControl* parent, int x, int y, const char* text);
TComboBox*    gui_create_combobox(TWinControl* parent, char* name);
TComboBoxEx*  gui_create_combobox_ex(TWinControl* parent, char* name);
TLabel*       gui_create_label(TWinControl* parent, char* name, char* caption);
TPanel*       gui_create_panel(TWinControl* parent, char* name);
TMemo*        gui_create_memo(TWinControl* parent, char* name);
TImage*       gui_create_image(TWinControl* parent, char* name);
TWebImage*    gui_create_webimage(TWinControl* parent, char* name);
TWebPage*     gui_create_webpage(TWinControl* parent, char* name);
TStringGrid*  gui_create_stringgrid(TWinControl* parent, char* name,
                                    int cols, int rows);
TScrollBar*   gui_create_scrollbar(TWinControl* parent, char* name,
                                   TScrollOrientation orientation);
TListView*    gui_create_listview(TWinControl* parent, char* name);

/* ============================================================================
   [11] PROTOTIPOS — desenho
============================================================================ */

void gui_draw_form(TForm* form);
void gui_draw_button(TButton* btn);
void gui_draw_edit(TEdit* edit);
void gui_draw_memo(TMemo* memo);
void gui_draw_checkbox(TCheckBox* cb);
void gui_draw_radiobutton(TRadioButton* rb);
void gui_draw_combobox(TComboBox* combo);
void gui_draw_combobox_ex(TComboBoxEx* combo);
void gui_draw_combobox_ex_popup(TComboBoxEx* combo);
void gui_draw_panel(TPanel* panel);
void gui_draw_label(TLabel* label);
void gui_draw_image(TImage* img);
void gui_draw_webimage(TWebImage* img);
void gui_draw_webpage(TWebPage* pg);
void gui_draw_stringgrid(TStringGrid* grid);
void gui_draw_scrollbar(TScrollBar* sb);
void gui_draw_listview(TListView* lv);

void gui_set_border_style(TForm* form, TBorderStyle style);

/* ============================================================================
   [12] PROTOTIPOS — gestao de janela (v4.2)
============================================================================ */

/** @brief Guarda a geometria actual como "normal". Idempotente. */
void gui_form_save_geometry(TForm* form);

/** @brief Minimiza. Nao mexe em Visible: o compositor decide nao desenhar,
 *         para que o botao da taskbar continue a existir. */
void gui_form_minimize(TForm* form);

/** @brief Maximiza. Width/Height mantem-se (buffer de tamanho fixo). */
void gui_form_maximize(TForm* form);

/** @brief Volta ao estado normal, reponto a geometria guardada. */
void gui_form_restore(TForm* form);

/** @brief Alterna maximizado/normal. */
void gui_form_toggle_maximize(TForm* form);

/**
 * @brief Hit-test dos botoes da barra de titulo.
 * @param local_x, local_y coordenadas LOCAIS ao form
 * @return GUI_TB_NADA / MINIMIZAR / MAXIMIZAR / FECHAR
 */
int gui_form_titlebar_hit(TForm* form, int local_x, int local_y);

/**
 * @brief Posicoes dos botoes em coordenadas locais.
 *        Saida -9999 quando o botao esta desactivado.
 *        Qualquer ponteiro pode ser NULL.
 */
void gui_form_button_rects(TForm* form,
                           int* min_x, int* max_x, int* close_x,
                           int* btn_y, int* btn_w, int* btn_h);

#endif /* GUI_H */
