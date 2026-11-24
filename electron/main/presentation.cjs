'use strict';

function presentWindow({ app, window, hidden = false }) {
  // Hidden regression runs must never activate the app or its window.
  if (hidden || !window || window.isDestroyed()) return null;
  if (window.isMinimized()) window.restore();
  window.show();
  app.focus({ steal: true });
  window.focus();
  return { browserWindowId: window.id, visible: window.isVisible(), focused: window.isFocused(), bounds: window.getBounds() };
}

module.exports = { presentWindow };
