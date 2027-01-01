#include "document.h"

static void append(Document *document, const char *text) {
    str_append(&document->text, slice_of(text));
}

static void append_html(Document *document, Slice text) {
    for (size_t i = 0; i < text.len; i++) {
        switch (text.data[i]) {
        case '&':
            append(document, "&amp;");
            break;
        case '<':
            append(document, "&lt;");
            break;
        case '>':
            append(document, "&gt;");
            break;
        case '"':
            append(document, "&quot;");
            break;
        default:
            str_push(&document->text, text.data[i]);
        }
    }
}

void document_start(Document *document, const char *title) {
    if (document->format == FORMAT_MARKDOWN) {
        str_append_format(&document->text, "# %s\n", title);
        return;
    }
    append(document, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                     "<title>");
    append_html(document, slice_of(title));
    append(document, "</title>\n</head>\n<body>\n<h1>");
    append_html(document, slice_of(title));
    append(document, "</h1>\n");
}

void document_finish(Document *document) {
    if (document->format == FORMAT_HTML) {
        append(document, "</body>\n</html>\n");
    }
}

void document_heading(Document *document, int level, Slice text) {
    if (document->format == FORMAT_MARKDOWN) {
        append(document, "\n");
        for (int i = 0; i < level; i++) {
            append(document, "#");
        }
        append(document, " ");
        str_append(&document->text, text);
        append(document, "\n");
        return;
    }
    str_append_format(&document->text, "<h%d>", level);
    append_html(document, text);
    str_append_format(&document->text, "</h%d>\n", level);
}

void document_text(Document *document, Slice text) {
    if (document->format == FORMAT_MARKDOWN) {
        append(document, "\n");
        str_append(&document->text, text);
        append(document, "\n");
        return;
    }
    append(document, "<p>");
    append_html(document, text);
    append(document, "</p>\n");
}

static void markdown_cell(Document *document, const Column *column, Slice cell) {
    if (column->max_length != 0) {
        cell = utf8_prefix(cell, column->max_length);
    }
    size_t length = utf8_length(cell);
    for (size_t i = 0; i < cell.len; i++) {
        length += cell.data[i] == '|';
    }
    append(document, "| ");
    for (; length < column->width; length++) {
        append(document, " ");
    }
    for (size_t i = 0; i < cell.len; i++) {
        if (cell.data[i] == '|') {
            append(document, "\\");
        }
        str_push(&document->text, cell.data[i]);
    }
    append(document, " ");
}

static void html_cell(Document *document, const char *tag, const Column *column, Slice cell) {
    const char *style = column->align == ALIGN_RIGHT ? " style=\"text-align: right\"" : "";
    str_append_format(&document->text, "<%s%s>", tag, style);
    append_html(document, utf8_trim(cell));
    str_append_format(&document->text, "</%s>", tag);
}

static const char *markdown_rule(const Column *column) {
    return column->align == ALIGN_RIGHT ? "---:" : "---";
}

void table_start(Document *document, const Column *columns, size_t count) {
    document->columns = columns;
    document->column_count = count;
    if (document->format == FORMAT_MARKDOWN) {
        append(document, "\n");
        for (size_t i = 0; i < count; i++) {
            markdown_cell(document, &columns[i], slice_of(columns[i].title));
        }
        append(document, "|\n");
        for (size_t i = 0; i < count; i++) {
            markdown_cell(document, &columns[i], slice_of(markdown_rule(&columns[i])));
        }
        append(document, "|\n");
        return;
    }
    append(document, "<table>\n<thead>\n<tr>");
    for (size_t i = 0; i < count; i++) {
        html_cell(document, "th", &columns[i], slice_of(columns[i].title));
    }
    append(document, "</tr>\n</thead>\n<tbody>\n");
}

void table_row(Document *document, Str *cells) {
    bool is_markdown = document->format == FORMAT_MARKDOWN;
    append(document, is_markdown ? "" : "<tr>");
    for (size_t i = 0; i < document->column_count; i++) {
        const Column *column = &document->columns[i];
        if (is_markdown) {
            markdown_cell(document, column, str_slice(&cells[i]));
        } else {
            html_cell(document, "td", column, str_slice(&cells[i]));
        }
        str_free(&cells[i]);
    }
    append(document, is_markdown ? "|\n" : "</tr>\n");
}

void table_end(Document *document) {
    if (document->format == FORMAT_HTML) {
        append(document, "</tbody>\n</table>\n");
    }
}
