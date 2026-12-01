'use strict';

/*
 * Browser UI for shipbill. Everything about the data (fields, labels, required flags, code lists, parties) comes
 * from GET /api/reference, which the C backend builds from its field tables. Every edit is sent to the server, and
 * the server's validation decides what is wrong. This file only lays the bill out and keeps the screen in step.
 */

const state = {
  ref: null,          // fields, codes, parties
  bills: [],          // summaries for the list
  query: '',
  current: null,      // { bill, totals, errors, warnings, issues }
  fieldErrors: {},    // path -> message, from a 422 reply
  saving: false,
  pending: false,     // another save was asked for while one was running
  lastStamp: '',
};

const $ = (selector) => document.querySelector(selector);

/* ---- Small helpers ---------------------------------------------------------------------------------------------- */

/* Builds an element. Text children are always text nodes, never parsed as HTML. */
function h(tag, props, ...children) {
  const el = document.createElement(tag);
  for (const [key, value] of Object.entries(props || {})) {
    if (value === null || value === undefined || value === false) continue;
    if (key === 'class') el.className = value;
    else if (key === 'dataset') Object.assign(el.dataset, value);
    else if (key.startsWith('on')) el.addEventListener(key.slice(2), value);
    else if (key in el) el[key] = value;
    else el.setAttribute(key, value === true ? '' : value);
  }
  for (const child of children.flat(Infinity)) {
    if (child === null || child === undefined || child === false) continue;
    el.append(child instanceof Node ? child : String(child));
  }
  return el;
}

function today() {
  return new Date().toLocaleDateString('en-CA'); // local YYYY-MM-DD; toISOString would give the UTC date
}

function getAt(obj, path) {
  return path.split('.').reduce((o, k) => (o == null ? undefined : o[k]), obj);
}

function setAt(obj, path, value) {
  const keys = path.split('.');
  const last = keys.pop();
  keys.reduce((o, k) => o[k], obj)[last] = value;
}

function plural(n, word) {
  return `${n} ${word}${n === 1 ? '' : 's'}`;
}

let toastTimer;
function toast(message) {
  const el = $('#toast');
  el.textContent = message;
  el.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), 2600);
}

async function api(method, url, body) {
  const options = { method, headers: {} };
  if (method !== 'GET') {
    options.headers['Content-Type'] = 'application/json'; // required by the server for every change
    options.body = JSON.stringify(body === undefined ? {} : body);
  }
  let response;
  try {
    response = await fetch(url, options);
  } catch {
    throw Object.assign(new Error('The shipbill server is not reachable. Is shipbill-web still running?'), { status: 0 });
  }
  const data = response.status === 204 ? null : await response.json().catch(() => null);
  if (!response.ok) {
    throw Object.assign(new Error((data && data.error) || response.statusText), { status: response.status, data });
  }
  return data;
}

/* ---- Reference data --------------------------------------------------------------------------------------------- */

function fieldsOf(set) {
  return state.ref.fields[set];
}

function fieldDef(set, key) {
  return fieldsOf(set).find((f) => f.key === key);
}


function partyById(kind, id) {
  return state.ref.parties[kind].find((p) => String(p.id) === String(id));
}

function portName(list, code) {
  const port = state.ref.codes[list].find((c) => c.code === code);
  return port ? port.label : code || '?';
}

/* The choices a select offers, or null for a free-typed field. `path` locates the record (for branch owners). */
function choicesFor(f, path) {
  if (f.codes) {
    return state.ref.codes[f.codes].map((c) => ({ value: c.code, label: `${c.label} (${c.code})` }));
  }
  if (!f.ref) return null;
  const bill = state.current.bill;
  const business = state.ref.parties.business;
  const toChoice = (p) => ({ value: String(p.id), label: p.name });
  switch (f.ref) {
    case 'exporter': return state.ref.parties.exporter.map(toChoice);
    case 'consignee': return business.filter((p) => p.consignee).map(toChoice);
    case 'buyer': return business.filter((p) => p.buyer).map(toChoice);
    default: {
      const owner =
        f.ref === 'exporterBranch' ? partyById('exporter', bill.exporter_id)
        : f.ref === 'consigneeBranch' ? partyById('business', bill.consignee_id)
        : partyById('business', getAt(bill, path.replace(/\.[^.]+$/, '')).buyer_id);
      return owner ? owner.branches.map((b) => ({ value: String(b.id), label: `${b.name}, ${b.city}` })) : [];
    }
  }
}

/* A branch belongs to one party: when the party changes, a branch that is not its own is cleared. */
function clearStaleBranches(bill) {
  const keep = (kind, partyId, branchId) => {
    const party = partyById(kind, partyId);
    return party && party.branches.some((b) => String(b.id) === String(branchId)) ? branchId : '';
  };
  bill.exporter_branch_id = keep('exporter', bill.exporter_id, bill.exporter_branch_id);
  bill.consignee_branch_id = keep('business', bill.consignee_id, bill.consignee_branch_id);
  for (const invoice of bill.invoices) {
    invoice.buyer_branch_id = keep('business', invoice.buyer_id, invoice.buyer_branch_id);
  }
}

/* A new record with every field blank, then the same defaults the C backend gives (model.c). */
function blankRecord(set, defaults) {
  const record = {};
  for (const f of fieldsOf(set)) record[f.key] = f.type === 'bool' ? false : '';
  return Object.assign(record, defaults);
}

const newItem = () => blankRecord('item', { unit: 'PCS', igst_status: 'LUT' });
const NEW_RECORD = {
  invoices: () => Object.assign(
    blankRecord('invoice', { date: today(), currency: 'USD', contract_type: 'FOB', buyer_is_consignee: true }),
    { items: [newItem()] }),
  containers: () => blankRecord('container'),
  packing: () => blankRecord('packing'),
  documents: () => blankRecord('document', { issue_date: today() }),
  licences: () => blankRecord('licence'),
};

/* ---- Problems: from "Invoice 1 > Item 2 > Quantity" to a field path ------------------------------------------- */

const RECORD_WORDS = {
  'Invoice': ['invoices', 'invoice'],
  'Item': ['items', 'item'],
  'Container': ['containers', 'container'],
  'Packing range': ['packing', 'packing'],
  'Document': ['documents', 'document'],
  'Licence': ['licences', 'licence'],
};
const SECTION_WORDS = { Invoices: 'invoices', Items: 'items', Containers: 'containers' };
const CHARGE_WORDS = {
  'Freight': 'freight', 'Insurance': 'insurance', 'Commission': 'commission',
  'Discount': 'discount', 'Other deductions': 'other_deductions',
};

/* Returns { path, field } where path is a record or field path ('' for the whole bill). */
function issueTarget(where) {
  let path = '';
  let set = 'bill';
  const parts = where.split(' > ');
  for (let i = 0; i < parts.length; i++) {
    const match = parts[i].match(/^(.+) (\d+)$/);
    if (match && RECORD_WORDS[match[1]]) {
      const [list, recordSet] = RECORD_WORDS[match[1]];
      path = `${path ? `${path}.` : ''}${list}.${Number(match[2]) - 1}`;
      set = recordSet;
      continue;
    }
    if (i !== parts.length - 1) break;
    const label = parts[i];
    const f = fieldsOf(set).find((d) => d.label === label);
    if (f) return { path: `${path ? `${path}.` : ''}${f.key}`, field: true };
    if (CHARGE_WORDS[label]) return { path: `${path}.${CHARGE_WORDS[label]}_rate`, field: true };
    if (SECTION_WORDS[label]) return { path: `${path ? `${path}.` : ''}${SECTION_WORDS[label]}`, field: false };
  }
  return { path, field: false };
}

/* Errors from the server's checks, by field path, so they can sit under their fields. */
function issuesByPath() {
  const map = {};
  for (const issue of state.current.issues) {
    if (issue.level !== 'error') continue;
    const target = issueTarget(issue.where);
    if (target.field && !map[target.path]) map[target.path] = issue.message;
  }
  return map;
}

function showIssue(issue) {
  const target = issueTarget(issue.where);
  const field = target.field && document.querySelector(`[data-path="${CSS.escape(target.path)}"]`);
  if (field) {
    const details = field.closest('details');
    if (details) details.open = true;
    field.scrollIntoView({ block: 'center' });
    field.focus({ preventScroll: true });
    const wrapper = field.closest('.field');
    wrapper.classList.remove('flash');
    void wrapper.offsetWidth; // restart the animation
    wrapper.classList.add('flash');
    return;
  }
  const record = target.path && document.querySelector(`[data-record="${CSS.escape(target.path)}"]`);
  (record || $('.sheet')).scrollIntoView({ block: 'start' });
}

/* ---- Editing and saving ----------------------------------------------------------------------------------------- */

function edit(path, value, { rerender = false } = {}) {
  setAt(state.current.bill, path, value);
  delete state.fieldErrors[path];
  if (rerender) {
    clearStaleBranches(state.current.bill);
    render();
  }
  scheduleSave();
}

let saveTimer;
function scheduleSave() {
  clearTimeout(saveTimer);
  setSaveState('Saving…');
  saveTimer = setTimeout(save, 250);
}

async function save() {
  if (!state.current) return;
  if (state.saving) {
    state.pending = true;
    return;
  }
  state.saving = true;
  const id = state.current.bill.id;
  try {
    const result = await api('PUT', `/api/bills/${id}`, state.current.bill);
    if (state.current && state.current.bill.id === id) {
      if (state.pending) {
        // Newer edits are on their way; keep them, and take only the checks from this reply.
        Object.assign(state.current, { totals: result.totals, errors: result.errors, warnings: result.warnings, issues: result.issues });
      } else {
        state.current = result;
      }
      state.fieldErrors = {};
      setSaveState('Saved');
    }
    loadList();
  } catch (error) {
    if (error.status === 422 && error.data && error.data.fields) {
      state.fieldErrors = Object.fromEntries(error.data.fields.map((f) => [f.path, f.message]));
      setSaveState('Not saved: fix the highlighted fields', true);
    } else {
      setSaveState(`Not saved: ${error.message}`, true);
    }
  } finally {
    state.saving = false;
  }
  render();
  if (state.pending) {
    state.pending = false;
    save();
  }
}

let saveText = { text: '', failed: false };
function setSaveState(text, failed = false) {
  saveText = { text, failed };
  const el = $('.save-state');
  if (el) {
    el.textContent = text;
    el.classList.toggle('failed', failed);
  }
}

function addRecord(listPath, kind) {
  getAt(state.current.bill, listPath).push(kind === 'items' ? newItem() : NEW_RECORD[kind]());
  render();
  scheduleSave();
  // Put the cursor in the first field of the new record.
  const list = getAt(state.current.bill, listPath);
  const first = document.querySelector(`[data-record="${CSS.escape(`${listPath}.${list.length - 1}`)}"] input, [data-record="${CSS.escape(`${listPath}.${list.length - 1}`)}"] select`);
  if (first) first.focus();
}

function removeRecord(listPath, index, noun) {
  const list = getAt(state.current.bill, listPath);
  if (noun === 'invoice' && !confirm(`Remove invoice ${index + 1} and its items?`)) return;
  list.splice(index, 1);
  // Field errors are keyed by position, so they no longer line up.
  state.fieldErrors = {};
  render();
  scheduleSave();
}

/* ---- Rendering: fields ------------------------------------------------------------------------------------------ */

let inlineErrors = {};

function field(set, key, path, { wide = false, bare = false } = {}) {
  const f = fieldDef(set, key);
  if (!f) return null;
  const value = getAt(state.current.bill, path);
  const message = state.fieldErrors[path] || inlineErrors[path];
  const label = bare
    ? h('span', { class: 'visually-hidden' }, f.label)
    : h('span', {}, f.label, f.required ? h('span', { class: 'req', 'aria-hidden': 'true' }, ' *') : null);

  if (f.type === 'bool') {
    return h('label', { class: 'field check' },
      h('input', { type: 'checkbox', checked: Boolean(value), dataset: { path },
        onchange: (e) => edit(path, e.target.checked, { rerender: true }) }),
      h('span', {}, f.label));
  }

  let control;
  const choices = choicesFor(f, path);
  if (choices) {
    const known = choices.some((c) => c.value === String(value));
    control = h('select', { dataset: { path }, onchange: (e) => edit(path, e.target.value, { rerender: true }) },
      h('option', { value: '' }, f.required ? 'Choose' : 'None'),
      !known && value ? h('option', { value, selected: true }, `${value} (not on the list)`) : null,
      choices.map((c) => h('option', { value: c.value, selected: c.value === String(value) }, c.label)));
  } else {
    control = h('input', {
      type: f.type === 'date' ? 'date' : 'text',
      value: value == null ? '' : value,
      inputMode: f.type === 'number' ? 'decimal' : null,
      maxLength: f.maxLength || null,
      autocomplete: 'off',
      dataset: { path },
      onchange: (e) => edit(path, e.target.value),
    });
  }
  if (message) control.setAttribute('aria-invalid', 'true');
  return h('label', { class: `field${wide ? ' wide' : ''}${message ? ' invalid' : ''}` },
    label, control, message ? h('span', { class: 'message' }, message) : null);
}

function fieldGrid(set, keys, base, wideKeys = []) {
  const prefix = base ? `${base}.` : '';
  return h('div', { class: 'fields' }, keys.map((key) => field(set, key, prefix + key, { wide: wideKeys.includes(key) })));
}

/* ---- Rendering: the bill ---------------------------------------------------------------------------------------- */

const BILL_GROUPS = [
  { title: 'Job', keys: ['job_number', 'job_date'] },
  { title: 'Exporter and consignee', keys: ['exporter_id', 'exporter_branch_id', 'consignee_id', 'consignee_branch_id'] },
  { title: 'Route', keys: ['loading_port', 'destination_port', 'discharge_port'],
    note: 'Leave the port of discharge blank when it is the final destination.' },
  { title: 'Cargo', keys: ['cargo_type', 'seal_type', 'gross_weight', 'net_weight', 'weight_unit', 'total_packages', 'container_count', 'marks'],
    wide: ['marks'], note: 'Containers listed below replace the number of containers.' },
  { title: 'RBI waiver', keys: ['rbi_waiver_number', 'rbi_waiver_date'], note: 'Only when the export has a waiver. Enter both or neither.' },
];

const CHARGES = [
  ['freight', 'Freight'], ['insurance', 'Insurance'], ['commission', 'Commission'],
  ['discount', 'Discount'], ['other_deductions', 'Other deductions'],
];

const ROW_LISTS = [
  { list: 'containers', set: 'container', title: 'Containers', noun: 'container',
    note: 'Container numbers are checked against their ISO 6346 check digit.' },
  { list: 'packing', set: 'packing', title: 'Packing ranges', noun: 'packing range',
    note: 'Package numbers run upwards and ranges may not overlap.' },
  { list: 'documents', set: 'document', title: 'Supporting documents', noun: 'document' },
  { list: 'licences', set: 'licence', title: 'Licences', noun: 'licence' },
];

function section(title, note, action, ...content) {
  return h('section', { class: 'section' },
    h('div', { class: 'section-head' }, h('h2', {}, title), action),
    note ? h('p', { class: 'section-note' }, note) : null,
    content);
}

function renderHead(current) {
  const bill = current.bill;
  const ready = current.errors === 0;
  const title = bill.job_number ? `Job ${bill.job_number}` : `New bill ${bill.id}`;
  const route = bill.loading_port || bill.destination_port
    ? `${portName('loadingPorts', bill.loading_port)} → ${portName('destinationPorts', bill.destination_port)}`
    : 'Route not chosen yet';
  const stampKey = ready ? 'ready' : `${current.errors}`;
  const stamp = h('div', { class: `stamp ${ready ? 'ready' : 'problem'}`, role: 'img',
    'aria-label': ready ? 'Ready to file' : `${plural(current.errors, 'error')}, not ready to file` },
    ready ? 'Ready' : plural(current.errors, 'error'),
    h('small', {}, ready ? 'to file' : 'not ready to file'));
  if (state.lastStamp && state.lastStamp !== `${bill.id}:${stampKey}`) stamp.classList.add('struck');
  state.lastStamp = `${bill.id}:${stampKey}`;

  return h('header', { class: 'doc-head' },
    h('div', {},
      h('h1', { class: 'doc-title' }, title),
      h('p', { class: 'doc-route' }, route),
      h('p', { class: 'doc-total' }, current.totals === '-' ? 'No invoice amounts yet' : current.totals)),
    stamp,
    h('div', { class: 'doc-actions' },
      h('a', { class: 'button', href: `/api/bills/${bill.id}/flatfile`, download: '',
        title: ready ? '' : 'The file can be downloaded, but customs will reject it until the errors are fixed' },
      'Download .sb file'),
      h('button', { type: 'button', class: 'button danger', onclick: deleteBill }, 'Delete bill'),
      h('span', { class: `save-state${saveText.failed ? ' failed' : ''}`, role: 'status' }, saveText.text)));
}

function renderInvoice(invoice, i) {
  const base = `invoices.${i}`;
  const items = invoice.items.map((item, j) => {
    const itemBase = `${base}.items.${j}`;
    return h('div', { class: 'item', dataset: { record: itemBase } },
      h('div', { class: 'item-number' }, j + 1),
      h('div', {},
        fieldGrid('item', ['ritc_code', 'description', 'quantity', 'unit', 'unit_price', 'line_total'], itemBase, ['description']),
        h('p', { class: 'item-total' }, 'Item total ', h('strong', {}, `${invoice.currency} ${item._lineTotal || '0.00'}`)),
        h('details', { class: 'more', open: Boolean(item.scheme_code || item.igst_status === 'P') },
          h('summary', {}, 'Scheme and IGST'),
          fieldGrid('item', ['scheme_code', 'igst_status', 'taxable_value', 'igst_amount'], itemBase))),
      h('button', { type: 'button', class: 'remove', 'aria-label': `Remove item ${j + 1}`, title: 'Remove item',
        onclick: () => removeRecord(`${base}.items`, j, 'item') }, '×'));
  });

  return h('article', { class: 'invoice', dataset: { record: base } },
    h('div', { class: 'invoice-head' },
      h('h3', {}, `Invoice ${i + 1}`),
      h('span', { class: 'invoice-total' }, `${invoice.currency} ${invoice._total || '0.00'}`),
      h('button', { type: 'button', class: 'remove', 'aria-label': `Remove invoice ${i + 1}`, title: 'Remove invoice',
        onclick: () => removeRecord('invoices', i, 'invoice') }, '×')),
    fieldGrid('invoice', ['number', 'date', 'currency', 'contract_type', 'declared_total'], base),
    h('p', { class: 'subhead' }, 'Buyer'),
    h('div', { class: 'fields' },
      field('invoice', 'buyer_is_consignee', `${base}.buyer_is_consignee`),
      invoice.buyer_is_consignee ? null : field('invoice', 'buyer_id', `${base}.buyer_id`),
      invoice.buyer_is_consignee ? null : field('invoice', 'buyer_branch_id', `${base}.buyer_branch_id`)),
    h('p', { class: 'subhead' }, 'Charges: a rate or an amount, not both. A blank currency means the invoice currency.'),
    h('table', { class: 'charges' },
      h('thead', {}, h('tr', {}, h('th', {}, 'Charge'), h('th', {}, 'Rate (%)'), h('th', {}, 'Amount'), h('th', {}, 'Currency'))),
      h('tbody', {}, CHARGES.map(([prefix, title]) => h('tr', {},
        h('td', {}, title),
        ['rate', 'amount', 'currency'].map((part) =>
          h('td', {}, field('invoice', `${prefix}_${part}`, `${base}.${prefix}_${part}`, { bare: true }))))))),
    h('p', { class: 'subhead' }, 'Items'),
    items,
    h('p', {}, h('button', { type: 'button', class: 'link-button', onclick: () => addRecord(`${base}.items`, 'items') }, 'Add item')));
}

function renderRows({ list, set, title, noun, note }) {
  const rows = state.current.bill[list];
  const keys = fieldsOf(set).map((f) => f.key);
  return section(title, note,
    h('button', { type: 'button', class: 'button small', onclick: () => addRecord(list, list) }, `Add ${noun}`),
    rows.length === 0 ? h('p', { class: 'none' }, `No ${noun}s.`) : h('div', { class: 'rows' },
      rows.map((_, i) => h('div', { class: 'row', dataset: { record: `${list}.${i}` } },
        fieldGrid(set, keys, `${list}.${i}`),
        h('button', { type: 'button', class: 'remove', 'aria-label': `Remove ${noun} ${i + 1}`, title: `Remove ${noun}`,
          onclick: () => removeRecord(list, i, noun) }, '×')))));
}

function renderBill(current) {
  const bill = current.bill;
  const grouped = new Set(BILL_GROUPS.flatMap((g) => g.keys));
  const others = fieldsOf('bill').map((f) => f.key).filter((k) => !grouped.has(k));
  const groups = others.length ? [...BILL_GROUPS, { title: 'Other details', keys: others }] : BILL_GROUPS;

  return h('div', { class: 'sheet' },
    renderHead(current),
    groups.map((g) => section(g.title, g.note, null, fieldGrid('bill', g.keys, '', g.wide || []))),
    h('section', { class: 'section', dataset: { record: 'invoices' } },
      h('div', { class: 'section-head' }, h('h2', {}, 'Invoices'),
        h('button', { type: 'button', class: 'button small', onclick: () => addRecord('invoices', 'invoices') }, 'Add invoice')),
      bill.invoices.length === 0 ? h('p', { class: 'none' }, 'No invoices. A bill needs at least one.') : null,
      bill.invoices.map(renderInvoice)),
    ROW_LISTS.map((spec) => h('div', { dataset: { record: spec.list } }, renderRows(spec))));
}

function renderProblems(current) {
  const panel = $('#problems');
  panel.hidden = false;
  $('.app').classList.remove('no-problems');
  const sorted = [...current.issues].sort((a, b) => (a.level === b.level ? 0 : a.level === 'error' ? -1 : 1));
  panel.replaceChildren(
    h('h2', {}, 'Problems'),
    current.issues.length === 0
      ? h('p', { class: 'all-clear' }, 'Nothing blocks filing.')
      : h('p', { class: 'count' }, `${plural(current.errors, 'error')}, ${plural(current.warnings, 'warning')}`),
    h('ul', { class: 'issue-list' }, sorted.map((issue) => h('li', {},
      h('button', { type: 'button', class: `issue ${issue.level}`, onclick: () => showIssue(issue) },
        h('span', { class: 'where' }, issue.where || 'Bill'),
        issue.message)))));
}

/* Re-draws the open bill, keeping the cursor (and any half-typed text) where it was. */
function render() {
  const desk = $('#desk');
  if (!state.current) {
    $('#problems').hidden = true;
    $('.app').classList.add('no-problems');
    desk.replaceChildren(h('div', { class: 'empty' },
      h('p', { class: 'empty-title' }, 'Choose a bill to work on'),
      h('p', {}, 'Pick one from the list, or start a new bill.')));
    return;
  }

  const active = document.activeElement;
  const keep = active && active.dataset && active.dataset.path && desk.contains(active)
    ? { path: active.dataset.path, value: active.value, start: active.selectionStart, end: active.selectionEnd, text: active.type === 'text' }
    : null;

  inlineErrors = issuesByPath();
  desk.replaceChildren(renderBill(state.current));
  renderProblems(state.current);

  if (keep) {
    const el = desk.querySelector(`[data-path="${CSS.escape(keep.path)}"]`);
    if (el) {
      if (keep.text) el.value = keep.value;
      el.focus({ preventScroll: true });
      if (keep.text && keep.start !== null) el.setSelectionRange(keep.start, keep.end);
    }
  }
}

/* ---- The list of bills ------------------------------------------------------------------------------------------ */

function renderList() {
  const list = $('#bill-list');
  if (state.bills.length === 0) {
    list.replaceChildren(h('li', { class: 'list-note' },
      state.query ? `No bills match "${state.query}".` : 'No bills yet. Start one with New bill.'));
    return;
  }
  const selected = state.current && state.current.bill.id;
  list.replaceChildren(...state.bills.map((b) => h('li', {},
    h('button', { type: 'button', class: 'bill-row', 'aria-current': b.id === selected ? 'true' : null, onclick: () => openBill(b.id) },
      h('span', { class: 'job' }, b.jobNumber ? `Job ${b.jobNumber}` : `New bill ${b.id}`),
      h('span', { class: `status ${b.errors ? 'problem' : 'ready'}` }, b.errors ? plural(b.errors, 'error') : 'Ready'),
      h('span', { class: 'who' }, b.exporter || 'No exporter yet'),
      h('span', { class: 'route' }, `${b.loadingPort || '?'} → ${b.destinationPort || '?'}`),
      h('span', { class: 'money' }, b.totals === '-' ? '' : b.totals)))));
}

async function loadList() {
  try {
    const data = await api('GET', `/api/bills?q=${encodeURIComponent(state.query)}`);
    state.bills = data.bills;
    renderList();
  } catch (error) {
    $('#bill-list').replaceChildren(h('li', { class: 'list-note' }, error.message));
  }
}

async function openBill(id) {
  if (state.current && state.current.bill.id === id) return;
  try {
    state.current = await api('GET', `/api/bills/${id}`);
    state.fieldErrors = {};
    state.lastStamp = '';
    setSaveState('');
    history.replaceState(null, '', `#${id}`);
    render();
    renderList();
    window.scrollTo(0, 0);
  } catch (error) {
    toast(error.status === 404 ? 'That bill no longer exists.' : error.message);
    if (error.status === 404) history.replaceState(null, '', '#');
  }
}

async function newBill() {
  try {
    const created = await api('POST', '/api/bills', {});
    state.query = '';
    $('#search').value = '';
    await loadList();
    state.current = null;
    await openBill(created.bill.id);
    const first = $('#desk [data-path]');
    if (first) first.focus();
  } catch (error) {
    toast(error.message);
  }
}

async function deleteBill() {
  const bill = state.current.bill;
  const name = bill.job_number ? `job ${bill.job_number}` : `bill ${bill.id}`;
  if (!confirm(`Delete ${name}? This cannot be undone.`)) return;
  try {
    await api('DELETE', `/api/bills/${bill.id}`);
    state.current = null;
    history.replaceState(null, '', '#');
    render();
    await loadList();
    toast(`Deleted ${name}`);
  } catch (error) {
    toast(error.message);
  }
}

/* ---- Start ------------------------------------------------------------------------------------------------------ */

async function start() {
  $('#new-bill').addEventListener('click', newBill);
  let searchTimer;
  $('#search').addEventListener('input', (e) => {
    clearTimeout(searchTimer);
    searchTimer = setTimeout(() => {
      state.query = e.target.value.trim();
      loadList();
    }, 200);
  });

  try {
    state.ref = await api('GET', '/api/reference');
  } catch (error) {
    $('#desk').replaceChildren(h('div', { class: 'empty' }, h('p', { class: 'empty-title' }, 'Cannot load shipbill'), h('p', {}, error.message)));
    return;
  }
  await loadList();
  const fromHash = Number(location.hash.slice(1));
  if (fromHash) await openBill(fromHash);
  else render();
}

start();
