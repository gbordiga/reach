.pragma library

function isAtomicControl(item) {
    const s = item.toString()
    return s.indexOf("QQuickComboBox") >= 0
        || s.indexOf("QQuickButton") >= 0
        || s.indexOf("QQuickCheckBox") >= 0
        || s.indexOf("QQuickSwitch") >= 0
        || s.indexOf("QQuickTextField") >= 0
        || s.indexOf("QQuickTextArea") >= 0
        || s.indexOf("QQuickTextInput") >= 0
        || s.indexOf("QQuickTextEdit") >= 0
        || s.indexOf("QQuickSpinBox") >= 0
        || s.indexOf("QQuickRadioButton") >= 0
        || s.indexOf("DeviceTypePicker") >= 0
}

function collect(root, out) {
    if (!root || root.visible === false || root.enabled === false)
        return
    if (root.opacity !== undefined && root.opacity <= 0)
        return
    const children = root.children
    if (!children)
        return
    for (let i = 0; i < children.length; ++i) {
        const child = children[i]
        if (!child || child.visible === false || child.enabled === false)
            continue
        if (child.opacity !== undefined && child.opacity <= 0)
            continue
        if (child.activeFocusOnTab === true && out.indexOf(child) === -1)
            out.push(child)
        if (!isAtomicControl(child))
            collect(child, out)
    }
}

function isAncestor(ancestor, node) {
    let cur = node
    while (cur) {
        if (cur === ancestor)
            return true
        cur = cur.parent
    }
    return false
}

function cycleRoots(roots, activeItem, forward) {
    const items = []
    for (let i = 0; i < roots.length; ++i) {
        const r = roots[i]
        if (!r || r.visible === false)
            continue
        if (r.activeFocusOnTab === true && r.enabled !== false && items.indexOf(r) === -1)
            items.push(r)
        if (!isAtomicControl(r))
            collect(r, items)
    }
    if (items.length === 0)
        return false

    let idx = -1
    if (activeItem) {
        for (let i = 0; i < items.length; ++i) {
            if (items[i] === activeItem || isAncestor(items[i], activeItem)) {
                idx = i
                break
            }
        }
    }

    const nextIdx = forward
        ? (idx < 0 ? 0 : (idx + 1) % items.length)
        : (idx <= 0 ? items.length - 1 : idx - 1)
    items[nextIdx].forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    return true
}

function cycleModal(modal, activeItem, forward) {
    if (!modal)
        return false
    const roots = []
    if (modal.header)
        roots.push(modal.header)
    if (modal.contentItem)
        roots.push(modal.contentItem)
    if (modal.footer)
        roots.push(modal.footer)
    return cycleRoots(roots, activeItem, forward)
}
