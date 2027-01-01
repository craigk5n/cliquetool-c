/* Writing a document as either Markdown or HTML. */
#ifndef DOCUMENT_H
#define DOCUMENT_H

#include "../str.h"

typedef enum { FORMAT_MARKDOWN, FORMAT_HTML } Format;

typedef enum { ALIGN_LEFT, ALIGN_RIGHT } Align;

typedef struct {
    const char *title;
    Align align;
    /* Narrower cells are padded to this width in Markdown. */
    size_t width;
    /* Longer cells are cut to this many characters in Markdown. 0 for no limit. */
    size_t max_length;
} Column;

typedef struct {
    Str text;
    Format format;
    /* For the table being written. */
    const Column *columns;
    size_t column_count;
} Document;

void document_start(Document *document, const char *title);
void document_finish(Document *document);

void document_heading(Document *document, int level, Slice text);
void document_text(Document *document, Slice text);

/* `columns` must last until the table ends. */
void table_start(Document *document, const Column *columns, size_t count);
/* Takes ownership of the cells, one for each column. */
void table_row(Document *document, Str *cells);
void table_end(Document *document);

#endif
