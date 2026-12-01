# shipbill

A C application for preparing **Indian export shipping bills**: record the consignment, its invoices and items, containers, packing ranges, supporting documents and licences; check everything against customs rules; and export the ICEGATE-style `.sb` flat file.

One backend library, two frontends: a **terminal app** (`shipbill`) and a **web app** (`shipbill-web`). The web app is a small HTTP server written in C that serves a browser UI at http://localhost:8080.

It is a C rewrite of a React shipping-bill web app. The data model, validation rules, sample data and flat-file layout match the web app. Exact decimal arithmetic, an ISO 6346 container check and a few more consistency checks are new in this version.

```
ID    Job    Date       Exporter                 Consignee                Route          Total                    Status
------------------------------------------------------------------------------------------------------------------------
3000  2081   2026-09-18 Aarav Textiles Pvt Ltd   Northstar Trading Inc    INMUN1>USMSY   USD 195.38               ready
3001  2094   2026-10-02 Blue Harbor Exports      Al-Mansoor Trading FZE   INMUN1>AEJEA   USD 17,920.00            ready
3002  2101   2026-10-09 Apex Garments & Fashion~ EuroGlobal Fashion GmbH  INNSA1>DEHAM   EUR 14,800.00            ready
```

## Build and run

You need a C11 compiler and GNU make. On Windows, [WinLibs MinGW-w64](https://winlibs.com/) works (`winget install BrechtSanders.WinLibs.POSIX.UCRT`), with `mingw32-make` in place of `make`.

```sh
make            # builds build/shipbill and build/shipbill-web (.exe on Windows)
make test       # builds and runs the backend and web unit tests
make run        # starts the terminal program
make web        # starts the web app at http://localhost:8080
make clean
```

The Makefile has been tested with MinGW-w64 GCC 16 from PowerShell, cmd and Git Bash. The code is standard C11 with no platform-specific calls, so it should build unchanged with GCC or Clang on Linux and macOS, but that hasn't been tried.

## Using it in the browser

```sh
build/shipbill-web                 # then open http://localhost:8080
build/shipbill-web --port 9000 --db other.db
```

Run it from the project folder; it serves the page from `frontend/web/static` (or pass `--static DIR`).

- Bills are listed on the left with their status. Search matches job number, invoice number, party or port.
- The open bill is laid out as a document. Every change is saved as soon as you leave the field.
- The stamp in the corner says whether the bill is ready to file. The panel on the right lists every error and warning, and clicking one takes you to its field.
- Party, branch, port, currency and unit fields are dropdowns. Choosing a party limits its branch list to that party's branches.
- **Download .sb file** gives you the ICEGATE flat file.

The terminal app and the web app use the same `shipbill.db`. Run one at a time, because each keeps the bills in memory.

## Using it in the terminal

```sh
shipbill                      # interactive menus
shipbill list [QUERY]         # table of bills; QUERY matches job, invoice, party or port
shipbill show 3001            # one bill in full, with its problems
shipbill check 3001           # exit status 0 = ready to file, 1 = has errors
shipbill export 3001 [FILE]   # write shipping_bill_2094.sb
shipbill --db other.db list   # use another database file
```

The first run creates `shipbill.db` with the three sample bills from the web app. Every change in the menus is saved at once.

In the menus:
- A field that takes a code (port, currency, unit…) or a party lists its choices first.
- Enter keeps the current value and `-` clears it.
- A value is checked as you type it: unknown codes, a branch from another party, `12.5` packages and `2026-02-30` are all refused on the spot.
- Each bill screen ends with the bill's remaining errors and warnings.

## Project layout

The project is split into a **backend** library and two **frontends**. The backend knows nothing about terminals or HTTP. The frontends know nothing about file formats or business rules.

```
backend/                     libshipbill.a: the domain, no terminal I/O
├─ include/shipbill/         public API (the only headers the frontend and tests may include)
│  ├─ model.h                Bill, Invoice, Item… + field tables + type-safe growable lists
│  ├─ dec.h                  exact fixed-point decimals for money and quantities
│  ├─ rules.h                pure domain rules: totals, buyer, discharge port, container check digit…
│  ├─ validate.h             completeness and consistency checks → errors and warnings
│  ├─ store.h                bill store, text database, search
│  ├─ flatfile.h             ICEGATE .sb export
│  ├─ refdata.h              ports, parties, code lists
│  ├─ seed.h                 sample bills
│  └─ text.h                 string and date helpers
└─ src/                      their implementations

frontend/
├─ terminal/                 build/shipbill: the terminal program
│  ├─ main.c                 command line: options, commands, opening the database
│  ├─ menus.c/.h             interactive screens, the field editor and the list editor
│  ├─ views.c/.h             read-only screens: bill table, bill detail, problems, reference data
│  └─ console.c/.h           line input that ends cleanly when stdin ends (so it can be scripted)
└─ web/                      build/shipbill-web: the browser app
   ├─ src/
   │  ├─ main.c              options, opening the database, starting the server
   │  ├─ http.c/.h           minimal HTTP/1.1 server (Winsock or POSIX sockets), localhost only
   │  ├─ api.c/.h            JSON API routes over the backend, and static files
   │  └─ json.c/.h           JSON writer and a small strict parser
   └─ static/                index.html, style.css, app.js: no framework, no build step

tests/test_main.c            backend unit tests (no framework needed)
tests/web/test_web.c         JSON and API tests; calls the API handler directly, no sockets
```

The Makefile enforces the split. Backend files compile with only `backend/include` on the include path, so they cannot reach frontend code. Each frontend sees the public backend headers and its own folder, never the other frontend's.

### Web API

| Method and path | What it does |
| --- | --- |
| `GET /api/reference` | Field tables, code lists and parties. The browser builds its forms from these |
| `GET /api/bills?q=` | Bill summaries, newest first, with totals and error counts |
| `POST /api/bills` | Creates a bill with default values |
| `GET /api/bills/ID` | One bill, its totals and its problems |
| `PUT /api/bills/ID` | Replaces a bill. A malformed value gets a 422 listing each field's path and message, and the stored bill is left unchanged |
| `DELETE /api/bills/ID` | Deletes a bill |
| `GET /api/bills/ID/flatfile` | The `.sb` file as a download |

The server reads values through the same `field_set` parsing as the terminal app and checks bills with the same `validate_bill`. The browser holds no rules of its own: it shows whatever the server reports.

The server only listens on 127.0.0.1. Two checks stop other websites open in the same browser from using it. Requests must name `localhost` or `127.0.0.1` as their Host, which blocks DNS-rebinding pages. Requests that change data must be `application/json`, which a cross-site page can only send after a CORS preflight, and the server never approves one. Pages are also served with a Content-Security-Policy.

### Design notes

- **Field tables drive everything generic.** Each record type has a table of fields (`model.c`) giving each field's key, label, type, offset, flags and allowed codes. Saving, loading, the field editor and the basic checks (required, known code, whole number, non-negative) all walk these tables. Adding a field means adding one struct member and one table line.
- **No floating point for money.** `Dec` is an `int64_t` counting ten-thousandths. Multiplication is split into parts so it never needs a 128-bit intermediate, and overflow is reported instead of wrapping. `0.1 + 0.2` is exactly `0.3`, and 51 × 3.831 is exactly 195.381.
- **Parsing guarantees form; validation checks meaning.** `field_set` refuses malformed values (bad dates, fractions where a count is expected), so stored data is always well formed. `validate_bill` then checks what parsing cannot: required fields, codes and parties that exist, and rules that span fields.
- **A readable database.** `shipbill.db` is plain `key=value` lines under `[bill]`, `[invoice]`, `[item]`… sections. You can read it and diff it. Loading is strict: an unknown key or invalid value stops with its line number. Saves go to a temporary file first, which then replaces the database.
- **Scriptable.** Every prompt handles end of input, so `printf '...' | shipbill` runs the menus unattended. `check` returns a meaningful exit status for use in scripts or CI.

## Rules it checks

Ported from the web app (`schema.ts`, `bill-rules.ts`):

1. Ports are UN/LOCODEs. The port of loading must be an Indian port, and destinations must be foreign ports.
2. The discharge port is only entered when it differs from the final destination. Otherwise the destination is sent.
3. "Buyer is the consignee" sends the consignee as the buyer. Otherwise a buyer and the buyer's branch are required. Consignee and buyer pickers only list parties that have those roles.
4. A branch belongs to one party, so changing the party clears a branch that is no longer its own.
5. A charge (freight, insurance, commission, discount, other) is a rate **or** an amount, never both. A rate is at most 100%. A blank charge currency means the invoice currency.
6. An entered item total overrides quantity × unit price. A declared invoice total overrides the sum of its items. Totals are only added up per currency (`USD 16,875.00 + EUR 1,280.00`).
7. Listed containers replace the typed number of containers.
8. Taxable value and IGST amount apply only when IGST is paid (status `P`), and are then required.
9. An RBI waiver needs both its number and its date. Net weight cannot exceed gross weight. Packing ranges run upwards.
10. Counts and package numbers are whole numbers. ITC(HS) codes have 8 digits. Job numbers are digits only.

New in the C version:

- Container numbers are checked against the **ISO 6346 check digit**, and the error says which digit was expected.
- Duplicate invoice numbers and duplicate containers within a bill are errors.
- Overlapping packing ranges are errors.
- Warnings appear when packing ranges don't add up to the total packages, when a declared invoice total differs from its items, when containerised cargo has no containers, and when a typed container count is overridden by the listed containers.

## Differences from the web app

- The web app's sample container `MSKU4471023` has a wrong ISO 6346 check digit. The sample here uses `MSKU4471025`.
- The flat-file header is written `HREC*ZZ*…`. The web app wrote `HREC**ZZ*…`, with a doubled `*`.
- Party, port and code lists are fixed in `refdata.c`. Quick-adding parties is not ported.
