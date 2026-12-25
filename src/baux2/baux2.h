#ifndef BAUX2_H
#define BAUX2_H

#include "../../include/types.h"
#include "../../include/string.h"
#include "../../include/graphics.h"
#include "../../include/bmp.h"

#include "../../include/pon.h"

typedef enum {
	TOKEN_LPAREN,
	TOKEN_RPAREN,
	TOKEN_LBRACE,
	TOKEN_RBRACE,
	TOKEN_LBRACKET,
	TOKEN_RBRACKET,
	TOKEN_COMMA,
	TOKEN_DOT,
	TOKEN_SEMICOLON,
	TOKEN_PLUS,
	TOKEN_MINUS,
	TOKEN_STAR,
	TOKEN_SLASH,
	TOKEN_PERCENT,

	TOKEN_BANG,
	TOKEN_BANG_EQUAL,
	TOKEN_EQUAL,
	TOKEN_EQUAL_EQUAL,
	TOKEN_PLUS_EQUAL,
	TOKEN_MINUS_EQUAL,
	TOKEN_LESS,
	TOKEN_LESS_EQUAL,
	TOKEN_GREATER,
	TOKEN_GREATER_EQUAL,

	TOKEN_IDENT,
	TOKEN_STRING,
	TOKEN_NUMBER,

	TOKEN_IF,
	TOKEN_ELSE,
	TOKEN_WHILE,
	TOKEN_FOR,
	TOKEN_VAR,
	TOKEN_FUN,
	TOKEN_RETURN,
	TOKEN_PRINT,
	TOKEN_TRUE,
	TOKEN_FALSE,
	TOKEN_NIL,
	TOKEN_PANIC,
	TOKEN_BOOL_TYPE,
	TOKEN_FOR_END,
	TOKEN_CLASS,
	TOKEN_INSTANCE,
	TOKEN_IMPORT,

	TOKEN_BAU,
	TOKEN_PONDE,
	TOKEN_RING,
	TOKEN_FLUFFY,
	TOKEN_FUZZY,
	TOKEN_FUWA,
	TOKEN_MOCO,
	TOKEN_CHIHUAHUA,
	TOKEN_PERO,

	TOKEN_EOF,
	TOKEN_ERROR
} TokenType;

typedef struct {
	TokenType type;
	const char *start;
	int length;
	int line;
} Token;

typedef struct Expr Expr;
typedef struct Stmt Stmt;
typedef struct Value Value;
typedef struct Env Env;
typedef struct Array Array;
typedef struct Function Function;

typedef Value (*Native)(int arg_count, Value *args);

typedef enum {
	DRAW_RECT,
	DRAW_TEXT,
	DRAW_CIRCLE,
	DRAW_BITMAP
} DrawCmdType;

typedef struct {
	DrawCmdType type;
	int x, y, w, h;
	uint32 color;
	char *text;
	int font;
	Bitmap *bitmap;
	uint8 opacity;
} DrawCmd;

#define MAX_DRAW_CMDS 256

typedef struct {
	DrawCmd cmds[MAX_DRAW_CMDS];
	int count;
	PON_Comp *root_comp;
	Stmt **statements;
	int stmt_count;
	Env *env;
	char *source;
	Function *frame_callback;
	char asset_root[256];
	uint32 image_pixel_count;
	uint32 last_frame_tick;
	BOOL fatal_error;
} BAUx2_d;

typedef enum {
	EXPR_BINARY,
	EXPR_UNARY,
	EXPR_LITERAL,
	EXPR_VAR,
	EXPR_ASSIGN,
	EXPR_CALL,
	EXPR_LOGICAL,
	EXPR_ARRAY,
	EXPR_INDEX,
	EXPR_INDEX_ASSIGN,
} ExprType;

struct Expr {
	ExprType type;
	int line;
	union {
		struct {
			Expr *left;
			Token op;
			Expr *right;
		} binary;
		struct {
			Token op;
			Expr *right;
		} unary;
		struct {
			Token name;
		} var;
		struct {
			Token name;
			Expr *value;
		} assign;
		struct {
			Expr *callee;
			Expr **args;
			int argc;
		} call;
		struct {
			Expr *left;
			Token op;
			Expr *right;
		} logical;
		struct {
			Expr **elements;
			int count;
		} array;
		struct {
			Expr *object;
			Expr *index;
		} index;
		struct {
			Expr *object;
			Expr *index;
			Expr *value;
			Token op;
		} index_assign;
		struct {
			double number;
			bool boolean;
			bool is_nil;
			char *string;
			enum {
				LIT_NUMBER,
				LIT_BOOL,
				LIT_STRING,
				LIT_NIL
			} lit_type;
		} literal;
	};
};

typedef enum {
	STMT_EXPR,
	STMT_PRINT,
	STMT_VAR,
	STMT_BLOCK,
	STMT_IF,
	STMT_WHILE,
	STMT_FUNCTION,
	STMT_RETURN,
	STMT_PANIC,
	STMT_FOR_RANGE,
	STMT_IMPORT
} StmtType;

struct Stmt {
	StmtType type;
	union
	{
		struct {
			Expr *EXPR;
		} expr;
		struct {
			Expr *EXPR;
		} print;
		struct {
			Token *names;
			int name_count;
			Expr *initializer;
		} var;
		struct {
			Stmt **statements;
			int count;
		} block;
		struct {
			Expr *condition;
			Stmt *then_branch;
			Stmt *else_branch;
		} if_stmt;
		struct {
			Expr *condition;
			Stmt *body;
		} while_stmt;
		struct {
			Token name;
			Token *params;
			int param_count;
			Stmt **body;
			int body_count;
		} function;
		struct {
			Token keyword;
			Expr *value;
		} return_stmt;
		struct {
			Expr *message;
		} panic_stmt;
		struct {
			Expr *count_expr;
			Stmt *body;
		} for_range;
		struct {
			Token name;
		} import_stmt;
	};
};

typedef enum {
	VAL_NIL,
	VAL_BOOL,
	VAL_NUMBER,
	VAL_STRING,
	VAL_ARRAY,
	VAL_FUNCTION,
	VAL_NATIVE_FN
} ValueType;

struct Value {
	ValueType type;
	union {
		bool boolean;
		double number;
		char *string;
		Array *array;
		Function *fn;
		Native native;
	};
};

struct Array {
	Value *values;
	int len;
	Array *next;
};

typedef struct Env Env;

typedef struct {
	char *name;
	Value value;
	uint32 hash;
	bool ghost;
	bool is_pon_api;
} EnvEntry;

struct Env {
	Env *enclosing;
	EnvEntry *entries;
	int count;
	int capacity;
	int *name_slots;
	int name_slot_cap;
	int name_count;
	bool is_returning;
	Value return_value;
	Array *arrays;
};

struct Function {
	Token name;
	Token *params;
	int param_count;
	Stmt **body;
	int body_count;
	Env *closure;
};

struct Window;
typedef struct Window Window;
struct Process;
typedef struct Process Process;

void BAUx2_run(const char *source);
const char *nativefn_informat(Native native);

void BAUx2_cleanup_win(Window *win);
void BAUx2_cleanup_proc(Process *p);

void scanner_init(const char *source);
Token scan_token();

Stmt **parse(const char *source, int *count);

typedef void (*BAUx2_print_t)(const char *text);
extern BAUx2_print_t BAUx2_print;
extern int g_baux2_curr_pid;

Env *interpret(Stmt **statements, int count);
Value eval_expr(Expr *expr, Env *env);
void execute(Stmt *stmt, Env *env);
BOOL baux2_init_process_data(Process *p);

Value copy_value(Value value);
void free_value(Value value);

Env *new_env(Env *enclosing);
void env_clear(Env *env);
void env_define(Env *env, const char *name, Value value);
bool env_get(Env *env, Token name, Value *value);
bool env_assign(Env *env, Token name, Value value);
void free_env(Env *env);

void free_expr(Expr *expr);
void free_stmt(Stmt *stmt);

#endif