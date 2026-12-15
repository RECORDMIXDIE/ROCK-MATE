// ROCK-MATE tools: a minimal stand-in for the design canvas runtime (support.js), enough to render the approved mockup
// files (ux/canvas/project/*.dc.html) statically in headless Chrome for measurement and pixel comparison.
// Supports: <helmet> (moved to <head>; remote font links dropped), {{expr}} in text and attributes, <sc-for list as>,
// <sc-if value>, a Component class extending DCLogic with state / setState / renderVals. Event handlers are ignored.
// window.__STATE (an object) is merged into the component's initial state before the one render.
(function () {
    class DCLogic {
        constructor(props) { this.props = props || {}; this.state = {}; }
        setState(o) { Object.assign(this.state, o); }
        forceUpdate() {}
    }
    function evaluate(expr, scope) {
        const keys = Object.keys(scope);
        try { return new Function(...keys, 'return (' + expr + ');')(...keys.map(k => scope[k])); }
        catch (e) { return undefined; }
    }
    function interpolate(text, scope) {
        return text.replace(/\{\{([^}]+)\}\}/g, (_, e) => { const v = evaluate(e.trim(), scope); return v === undefined || v === null ? '' : String(v); });
    }
    function render(node, scope, out) {
        if (node.nodeType === Node.TEXT_NODE) { out.push(document.createTextNode(interpolate(node.nodeValue, scope))); return; }
        if (node.nodeType !== Node.ELEMENT_NODE) return;
        const tag = node.localName;
        if (tag === 'sc-for') {
            const m = /\{\{(.+)\}\}/.exec(node.getAttribute('list') || '');
            const list = m ? evaluate(m[1].trim(), scope) : [];
            const as = node.getAttribute('as') || 'item';
            (list || []).forEach((item, i) => {
                const s = Object.assign({}, scope); s[as] = item; s.$index = i;
                node.childNodes.forEach(c => render(c, s, out));
            });
            return;
        }
        if (tag === 'sc-if') {
            const m = /\{\{(.+)\}\}/.exec(node.getAttribute('value') || '');
            if (m && evaluate(m[1].trim(), scope)) node.childNodes.forEach(c => render(c, scope, out));
            return;
        }
        const el = node.cloneNode(false);
        for (const a of Array.from(node.attributes)) {
            if (/^on/i.test(a.name) || /^hint-/.test(a.name)) { el.removeAttribute(a.name); continue; }
            if (a.value.indexOf('{{') >= 0) el.setAttribute(a.name, interpolate(a.value, scope));
        }
        const kids = [];
        node.childNodes.forEach(c => render(c, scope, kids));
        kids.forEach(k => el.appendChild(k));
        out.push(el);
    }
    window.__renderDc = function () {
        const host = document.querySelector('x-dc');
        const helmet = host.querySelector('helmet');
        if (helmet) {
            Array.from(helmet.children).forEach(c => { if (c.localName !== 'link') document.head.appendChild(c.cloneNode(true)); });
            helmet.remove();
        }
        const scriptEl = document.querySelector('script[type="text/x-dc"]');
        const Component = new Function('DCLogic', scriptEl.textContent + '\n;return Component;')(DCLogic);
        const comp = new Component({});
        if (window.__STATE) Object.assign(comp.state, window.__STATE);
        const vals = comp.renderVals();
        const root = Array.from(host.children).find(c => c.nodeType === Node.ELEMENT_NODE);
        const out = [];
        render(root, vals, out);
        host.replaceWith(out[0]);
        out[0].id = 'artboard';
        return true;
    };
})();
