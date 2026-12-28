// The laboratory panel. It draws the model data.js made; names of the program go in as text only.
(function () {
  'use strict';
  const host = acquireVsCodeApi();
  const app = document.getElementById('app');
  const tip = document.getElementById('tip');
  let state = null;
  let zoom = (host.getState() || {}).zoom || '';
  let pointer = null;

  const KINDS = [['user', 'Your functions'], ['std', 'Standard library'], ['c', 'C'],
    ['wait', 'Waiting'], ['runtime', 'Runtime'], ['thread', 'Thread']];

  function make(tag, attributes, ...children) {
    const element = document.createElement(tag);
    for (const [name, value] of Object.entries(attributes || {})) {
      if (value === undefined || value === false) continue;
      if (name.startsWith('on')) element.addEventListener(name.slice(2), value);
      else element.setAttribute(name, value === true ? '' : value);
    }
    element.append(...children.filter((c) => c !== null && c !== undefined && c !== false));
    return element;
  }

  function ms(value) {
    if (!(value > 0)) return '0 ms';
    if (value < 0.001) return '<0.001 ms';
    if (value < 1) return `${value.toFixed(3)} ms`;
    if (value < 100) return `${value.toFixed(1)} ms`;
    if (value < 1000) return `${Math.round(value)} ms`;
    if (value < 60000) return `${(value / 1000).toFixed(2)} s`;
    return `${Math.floor(value / 60000)} min ${Math.round((value % 60000) / 1000)} s`;
  }
  function bytes(value) {
    const units = ['B', 'KB', 'MB', 'GB', 'TB'];
    let unit = 0;
    let rest = value || 0;
    while (rest >= 1024 && unit < units.length - 1) {
      rest /= 1024;
      unit += 1;
    }
    return `${unit ? rest.toFixed(1) : rest} ${units[unit]}`;
  }
  const count = (value) => (value || 0).toLocaleString('en-US');

  // ---- tooltip -------------------------------------------------------------------------------

  function showTip(title, rows, x, y) {
    tip.replaceChildren(make('strong', {}, title),
      ...rows.map(([label, value]) => make('div', { class: 'tip-row' },
        make('span', {}, label), make('span', {}, value))));
    tip.hidden = false;
    const width = tip.offsetWidth;
    const height = tip.offsetHeight;
    tip.style.left = `${Math.max(4, Math.min(x + 12, window.innerWidth - width - 4))}px`;
    tip.style.top = `${y + 16 + height > window.innerHeight
      ? Math.max(4, y - height - 10) : y + 16}px`;
  }
  const hideTip = () => { tip.hidden = true; };

  // `describe` returns [title, rows]
  function explain(element, describe) {
    element.addEventListener('mousemove', (event) => {
      const [title, rows] = describe(event);
      showTip(title, rows, event.clientX, event.clientY);
    });
    element.addEventListener('mouseleave', hideTip);
    element.addEventListener('focus', () => {
      const box = element.getBoundingClientRect();
      const [title, rows] = describe();
      showTip(title, rows, box.left, box.bottom - 12);
    });
    element.addEventListener('blur', hideTip);
  }

  // ---- header and summary --------------------------------------------------------------------

  function button(label, id, action, primary) {
    return make('button', { class: primary ? 'action primary' : 'action', 'data-focus': id,
      onclick: action }, label);
  }

  function header() {
    const { status, running, hasReport, file } = state;
    return make('header', {},
      make('h1', { title: file }, file),
      make('span', { class: `status ${status.kind}`, role: 'status' }, status.text),
      make('span', { class: 'actions' },
        running ? button('Stop', 'stop', () => host.postMessage({ type: 'stop' }), true)
          : button('Measure Again', 'again', () => host.postMessage({ type: 'again' }), true),
        hasReport && button('Text Report', 'report',
          () => host.postMessage({ type: 'report' }))));
  }

  function summary() {
    const s = state.model.summary;
    const card = (label, value, more) => make('div', { class: 'card' },
      make('div', { class: 'label' }, label), make('div', { class: 'value' }, value),
      make('div', { class: 'more' }, more || '\u00a0'));
    return make('section', { 'aria-label': 'Summary' },
      make('div', { class: 'cards' },
        card('Duration', ms(s.ms)),
        card('Threads', count(s.threads)),
        card('Memory', bytes(s.resident), `peak seen ${bytes(s.peakResident)}`),
        card('Allocated', bytes(s.bytes), `${count(s.allocations)} allocations`)),
      make('p', { class: 'note' },
        'Measuring slows the program down: use these times to compare, not as its real speed.'));
  }

  // ---- flame graph ---------------------------------------------------------------------------

  const ROW = 20;

  function pathTo(node, key) {
    if (node.key === key) return [node];
    for (const child of node.children) {
      if (!key.startsWith(child.key)) continue;
      const rest = pathTo(child, key);
      if (rest) return [node, ...rest];
    }
    return null;
  }

  function describeFrame(node, whole) {
    const rows = [];
    if (node.place && node.kind !== 'thread') rows.push(['Place', node.place]);
    if (node.calls) rows.push(['Calls', count(node.calls)]);
    const share = whole > 0 ? ` (${(100 * node.totalMs / whole).toFixed(1)}%)` : '';
    rows.push(['Total', `${ms(node.totalMs)}${share}`]);
    if (node.kind !== 'root') rows.push(['Self', ms(node.selfMs)]);
    rows.push(['Waiting', ms(node.waitedMs)]);
    return [node.name, rows];
  }

  function setZoom(key) {
    zoom = key;
    host.setState({ zoom });
    render();
  }

  function flame() {
    const root = state.model.tree;
    const trail = pathTo(root, zoom) || [root];
    const focused = trail[trail.length - 1];
    const width = Math.max(100, app.clientWidth - 2);
    const frames = [];
    let deepest = 0;

    const add = (node, depth, left, share, parent, ancestor) => {
      deepest = Math.max(deepest, depth);
      const pixels = share * width;
      const element = make('div', {
        class: `frame ${node.kind}${ancestor ? ' ancestor' : ''}${pixels < 24 ? ' slim' : ''}`,
        role: 'treeitem', tabindex: '-1', 'data-focus': `f${node.key}`,
        'aria-level': depth + 1,
        'aria-label': `${node.name}, total ${ms(node.totalMs)}, self ${ms(node.selfMs)}` +
          (node.calls ? `, ${count(node.calls)} calls` : ''),
      }, make('span', {}, node.label));
      element.style.left = `${left * 100}%`;
      element.style.width = `${share * 100}%`;
      element.style.top = `${depth * ROW}px`;
      const frame = { node, element, depth, left, share, parent };
      explain(element, () => describeFrame(node, root.totalMs));
      element.addEventListener('click', () => {
        hideTip();
        if (node.place) host.postMessage({ type: 'open', place: node.place });
        setZoom(node.key);
      });
      frames.push(frame);
      return frame;
    };

    let above = null;
    trail.slice(0, -1).forEach((node, depth) => { above = add(node, depth, 0, 1, above, true); });
    const walk = (node, depth, left, share, parent) => {
      const frame = add(node, depth, left, share, parent, false);
      const inside = node.children.reduce((total, child) => total + child.totalMs, 0);
      const whole = Math.max(node.totalMs, inside);
      let at = left;
      for (const child of node.children) {
        const part = whole > 0 ? share * child.totalMs / whole : 0;
        // under two pixels: nothing to see or to point at
        if (part * width >= 2) walk(child, depth + 1, at, part, frame);
        at += part;
      }
    };
    walk(focused, trail.length - 1, 0, 1, above);

    // one tab stop; the arrows move between the frames
    const current = frames.find((f) => f.node === focused);
    current.element.setAttribute('tabindex', '0');
    const graph = make('div', { class: 'flame', role: 'tree', 'aria-label': 'Flame graph' },
      ...frames.map((f) => f.element));
    graph.style.height = `${(deepest + 1) * ROW}px`;
    graph.addEventListener('keydown', (event) => {
      const here = frames.find((f) => f.element === document.activeElement);
      if (!here) return;
      const row = frames.filter((f) => f.depth === here.depth).sort((a, b) => a.left - b.left);
      const index = row.indexOf(here);
      let next = null;
      if (event.key === 'ArrowLeft') next = row[index - 1];
      else if (event.key === 'ArrowRight') next = row[index + 1];
      else if (event.key === 'ArrowUp') next = here.parent;
      else if (event.key === 'ArrowDown') {
        next = frames.filter((f) => f.parent === here).sort((a, b) => b.share - a.share)[0];
      } else if (event.key === 'Enter' || event.key === ' ') here.element.click();
      else if (event.key === 'Escape' || event.key === 'Backspace') {
        if (trail.length > 1) setZoom(trail[trail.length - 2].key);
      } else return;
      event.preventDefault();
      if (next) next.element.focus();
    });

    const crumbs = make('nav', { class: 'crumbs', 'aria-label': 'Zoom' },
      ...trail.map((node, i) => (i === trail.length - 1
        ? make('span', { class: 'here' }, node.name)
        : make('button', { class: 'link', 'data-focus': `c${node.key}`,
          onclick: () => setZoom(node.key) }, node.name))));
    const legend = make('div', { class: 'legend' },
      ...KINDS.map(([kind, label]) => make('span', {},
        make('i', { class: `swatch ${kind}` }), label)));

    return make('section', {},
      make('h2', {}, 'Where the time went'),
      make('p', { class: 'hint' }, 'Width is total time, rows are call depth; threads run side ' +
        'by side. Click a frame to zoom and open its line. Keys: arrows, Enter, Escape.'),
      legend, trail.length > 1 && crumbs, graph,
      state.model.summary.cut &&
        make('p', { class: 'note' }, 'Only the 200 entries with the most time are shown.'));
  }

  // ---- time axis -----------------------------------------------------------------------------

  const SVG = 'http://www.w3.org/2000/svg';
  const SPAN = 1000;
  const HIGH = 56;
  // kinds of waiting, bottom of the stack first
  const WAITS = [['channel.receive', 'receive', 'Channel receive'],
    ['channel.send', 'send', 'Channel send'], ['mutex.lock', 'lock', 'Mutex lock'],
    ['sleep', 'sleeping', 'Sleep'], ['wait for threads', 'join', 'Wait for threads']];
  let cursor = null;

  function shape(tag, attributes) {
    const element = document.createElementNS(SVG, tag);
    for (const [name, value] of Object.entries(attributes)) element.setAttribute(name, value);
    return element;
  }

  // one chart: for each interval, stacked bars [class, value] from the bottom
  function track(title, top, legend, list, end, bars) {
    const svg = shape('svg', { viewBox: `0 0 ${SPAN} ${HIGH}`, preserveAspectRatio: 'none',
      'aria-hidden': 'true' });
    for (const part of list) {
      const x = (part.from / end) * SPAN;
      const wide = ((part.to - part.from) / end) * SPAN;
      let base = HIGH;
      for (const [kind, value] of bars(part)) {
        const tall = Math.min(base, (value / top.value) * HIGH);
        if (!(tall > 0)) continue;
        base -= tall;
        svg.append(shape('rect', { class: `bar ${kind}`, x, y: base, width: wide + 0.3,
          height: tall }));
      }
    }
    return make('div', { class: 'track' },
      make('div', { class: 'track-head' }, make('strong', {}, title),
        make('span', { class: 'legend' }, ...legend.map(([kind, label]) => make('span', {},
          make('i', { class: `swatch ${kind}` }), label))),
        make('span', { class: 'top' }, top.label)),
      svg);
  }

  function timeline() {
    const list = state.model.timeline;
    if (!list.length) return null;
    const end = list[list.length - 1].to;
    const most = (of) => list.reduce((top, part) => Math.max(top, of(part)), 0);
    const waitOf = (part) => Object.values(part.waits).reduce((a, b) => a + b, 0);
    const known = WAITS.map(([name]) => name);
    const others = (part) => Object.entries(part.waits)
      .reduce((total, [name, value]) => (known.includes(name) ? total : total + value), 0);
    const memory = most((p) => p.resident) || 1;
    // the clock and the sums are read a moment apart: a hair over a whole number is that number
    const waiting = Math.max(1, Math.ceil(most(waitOf) - 0.1));
    const seen = WAITS.filter(([name]) => list.some((part) => part.waits[name]));
    const otherSeen = list.some((part) => others(part) > 0);
    const workers = list[list.length - 1].workers;

    const waited = seen.length || otherSeen;
    const tracks = [
      track('Memory', { value: memory, label: `top ${bytes(memory)}` }, [], list, end,
        (part) => [['mem', part.resident]]),
      track(`Workers (${workers})`, { value: 1, label: 'top 100%' },
        [['busy', 'Running'], ['starved', 'Idle while a thread was ready'], ['idle', 'Idle']],
        list, end, (part) => [['busy', part.running], ['starved', part.idleReady],
          ['idle', part.idle]]),
      !waited ? make('p', { class: 'hint' }, 'No thread waited.')
        : track('Threads waiting (average)', { value: waiting, label: `top ${waiting}` },
        [...seen.map(([, kind, label]) => [kind, label]),
          ...(otherSeen ? [['other', 'Input and other']] : [])],
        list, end, (part) => [...WAITS.map(([name, kind]) => [kind, part.waits[name] || 0]),
          ['other', others(part)]]),
    ];
    const line = make('div', { class: 'cursor', hidden: true });
    const plot = make('div', { class: 'chart', tabindex: '0', 'data-focus': 'timeline',
      role: 'group', 'aria-label': 'Time line. Left and right arrows read the values.' },
    ...tracks, line);

    const describe = () => {
      const index = Math.max(0, list.findIndex((part) => cursor <= part.to));
      const part = list[index];
      line.hidden = false;
      line.style.left = `${(((part.from + part.to) / 2) / end) * 100}%`;
      const percent = (value) => `${Math.round(value * 100)}%`;
      return [`${ms(part.from)} – ${ms(part.to)}`, [
        ['Memory', bytes(part.resident)],
        ['Allocated so far', bytes(part.bytes)],
        ['Running', percent(part.running)],
        ['Idle while ready', percent(part.idleReady)],
        ['Idle', percent(part.idle)],
        ...Object.entries(part.waits).sort((a, b) => b[1] - a[1])
          .map(([name, value]) => [`Waiting: ${name}`, value.toFixed(2)]),
      ]];
    };
    const at = (event) => {
      const box = plot.getBoundingClientRect();
      cursor = Math.max(0, Math.min(1, (event.clientX - box.left) / box.width)) * end;
    };
    plot.addEventListener('mousemove', (event) => {
      at(event);
      showTip(...describe(), event.clientX, event.clientY);
    });
    plot.addEventListener('mouseleave', () => { hideTip(); line.hidden = true; });
    plot.addEventListener('blur', () => { hideTip(); line.hidden = true; });
    const read = () => {
      const [title, rows] = describe();
      const box = plot.getBoundingClientRect();
      showTip(title, rows, box.left + (cursor / end) * box.width, box.top);
      plot.setAttribute('aria-label',
        `${title}: ${rows.map((row) => row.join(' ')).join(', ')}`);
    };
    plot.addEventListener('focus', () => {
      if (cursor === null) cursor = list[0].to;
      read();
    });
    plot.addEventListener('keydown', (event) => {
      let index = Math.max(0, list.findIndex((part) => cursor <= part.to));
      if (event.key === 'ArrowLeft') index -= 1;
      else if (event.key === 'ArrowRight') index += 1;
      else if (event.key === 'Home') index = 0;
      else if (event.key === 'End') index = list.length - 1;
      else return;
      event.preventDefault();
      cursor = list[Math.max(0, Math.min(list.length - 1, index))].to;
      read();
    });

    return make('section', {},
      make('h2', {}, 'Over time'),
      list.length < 2 && make('p', { class: 'hint' }, 'A picture is taken four times a second: ' +
        'a run this short shows little more than its average.'),
      plot,
      make('div', { class: 'axis' }, make('span', {}, '0 ms'), make('span', {}, ms(end / 2)),
        make('span', {}, ms(end))));
  }

  // ---- tables --------------------------------------------------------------------------------

  // table id -> {column, down}
  const orders = {};

  function link(place, id) {
    if (!place) return '';
    if (!/(\.sqt:\d+|(^|\s)[A-Za-z_][\w/]*:\d+)/.test(place)) return place;
    return make('button', { class: 'link', 'data-focus': id,
      onclick: () => host.postMessage({ type: 'open', place }) }, place);
  }

  // columns: [title, value of a row (sorted by), cell of a row (shown; optional), is a number]
  function table(id, caption, hint, rows, columns) {
    const order = orders[id] || (orders[id] = { column: -1, down: true });
    const sorted = [...rows];
    if (order.column >= 0) {
      const value = columns[order.column][1];
      sorted.sort((a, b) => {
        const x = value(a);
        const y = value(b);
        const by = typeof x === 'number' ? x - y : String(x).localeCompare(String(y));
        return order.down ? -by : by;
      });
    }
    const head = make('tr', {}, ...columns.map(([title, , , number], column) => make('th',
      { scope: 'col', class: number ? 'number' : undefined,
        'aria-sort': order.column !== column ? 'none' : order.down ? 'descending' : 'ascending' },
      make('button', { class: 'sort', 'data-focus': `s${id}${column}`, onclick: () => {
        order.down = order.column === column ? !order.down : Boolean(number);
        order.column = column;
        render();
      } }, title, order.column === column ? (order.down ? ' ▾' : ' ▴') : ''))));
    const body = sorted.map((row, index) => make('tr', {}, ...columns.map(
      ([, value, cell, number], column) => make('td', { class: number ? 'number' : undefined },
        cell ? cell(row, `l${id}${column}:${index}`) : String(value(row))))));
    return make('section', {}, make('h2', {}, caption), hint && make('p', { class: 'hint' }, hint),
      make('div', { class: 'scroll' },
        make('table', {}, make('thead', {}, head), make('tbody', {}, ...body))));
  }

  const number = (title, of, show) => [title, of, (row) => show(of(row)), true];
  const place = (title, of) => [title, of, (row, id) => link(of(row), id), false];

  function tables() {
    const { channels, otherChannels, locks, externs } = state.model;
    const worst = (row) => [...(row.senderPlaces || []), ...(row.receiverPlaces || [])]
      .sort((a, b) => b.ms - a.ms)[0];
    return [
      channels.length && table('ch', 'Channels', otherChannels && otherChannels.count
        ? `${count(otherChannels.count)} more channels are not listed.` : '', channels, [
        number('#', (c) => c.number, String),
        place('Created', (c) => c.created),
        number('Capacity', (c) => c.capacity, count),
        number('Sends', (c) => c.sends, count),
        number('Receives', (c) => c.receives, count),
        number('Max held', (c) => c.mostHeld, count),
        number('Send wait', (c) => c.senderMs, ms),
        number('Recv wait', (c) => c.receiverMs, ms),
        number('Blocked', (c) => c.sendersWaiting + c.receiversWaiting, count),
        place('Slowest at', (c) => (worst(c) || {}).place || ''),
      ]),
      locks.length && table('mx', 'Mutex locks', 'By the function that takes the lock.', locks, [
        ['Function', (l) => l.name],
        place('Place', (l) => l.place),
        number('Locks', (l) => l.calls, count),
        number('Waited', (l) => l.waitedMs, ms),
      ]),
      externs.length && table('c', 'C calls', '', externs, [
        ['Function', (e) => e.name.replace(/^extern /, '')],
        number('Calls', (e) => e.calls, count),
        number('Total', (e) => e.ms, ms),
        number('Longest', (e) => e.longestMs, ms),
      ]),
    ];
  }

  // ---- everything ----------------------------------------------------------------------------

  // a button replaced between press and release gets no click: nothing moves while one is down
  let held = false;
  let late = false;
  const release = () => {
    held = false;
    // the click comes right after the release
    setTimeout(() => { if (late && !held) render(); }, 0);
  };
  document.addEventListener('pointerdown', () => { held = true; }, true);
  document.addEventListener('pointerup', release, true);
  document.addEventListener('pointercancel', release, true);
  window.addEventListener('blur', release);

  function render() {
    if (!state) return;
    late = held;
    if (held) return;
    const focus = document.activeElement && document.activeElement.getAttribute('data-focus');
    const parts = [header()];
    if (state.model) parts.push(summary(), timeline(), flame(), ...tables());
    else parts.push(make('p', { class: 'empty' }, state.running
      ? 'The numbers appear when the program starts. Its output and input are in the terminal.'
      : 'There is nothing to show: the program did not run.'));
    // the height stays while the parts are replaced, so the panel does not jump
    app.style.minHeight = `${app.offsetHeight}px`;
    app.replaceChildren(...parts.filter(Boolean));
    app.style.minHeight = '';
    hideTip();
    if (focus) {
      const again = app.querySelector(`[data-focus="${CSS.escape(focus)}"]`);
      if (again) again.focus({ preventScroll: true });
    } else if (pointer) {
      const under = document.elementFromPoint(pointer.x, pointer.y);
      if (under) under.dispatchEvent(new MouseEvent('mousemove',
        { clientX: pointer.x, clientY: pointer.y, bubbles: true }));
    }
  }

  document.addEventListener('mousemove', (event) => {
    if (event.isTrusted) pointer = { x: event.clientX, y: event.clientY };
  });
  document.documentElement.addEventListener('mouseleave', () => { pointer = null; hideTip(); });
  window.addEventListener('scroll', hideTip);

  let width = 0;
  new ResizeObserver(() => {
    if (app.clientWidth === width) return;
    width = app.clientWidth;
    render();
  }).observe(app);

  window.addEventListener('message', (event) => {
    if (event.data && event.data.type === 'state') {
      state = event.data;
      render();
    }
  });
  host.postMessage({ type: 'ready' });
}());
