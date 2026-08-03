// SPDX-License-Identifier: GPL-3.0
// The ledger of what plugins have contributed. Pure: no DOM, no Preact, no
// import of anything a plugin gave us -- it stores values, it never calls them.
// Everything registered here is reverted by removePlugin, which is what makes
// "disabled" mean disabled instead of "stopped being called".

export function qualify(pluginId, localId) {
  return pluginId + ":" + localId;
}

export function createRegistry() {
  // Insertion order matters: contributions are painted in lists, and an order
  // that shuffles between repaints is a defect the operator sees.
  const items = [];

  const indexOfKey = (key) => items.findIndex((c) => c.key === key);

  return {
    add(pluginId, kind, localId, value) {
      const key = qualify(pluginId, localId);
      if (indexOfKey(key) !== -1)
        throw new Error("duplicate contribution id: " + key);
      items.push({ key, pluginId, kind, localId, value });
      return key;
    },
    removePlugin(pluginId) {
      for (let i = items.length - 1; i >= 0; i--)
        if (items[i].pluginId === pluginId) items.splice(i, 1);
    },
    byKind(kind) {
      return items.filter((c) => c.kind === kind);
    },
    has(key) {
      return indexOfKey(key) !== -1;
    },
    // Structure only, for comparing before/after without touching the values.
    snapshot() {
      return items.map((c) => ({ key: c.key, kind: c.kind }));
    },
  };
}
