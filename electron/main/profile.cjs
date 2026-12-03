'use strict';
const { isAbsolute, join, resolve } = require('node:path');

function profileDirectory({ temporary, appData, configured, name = 'CavoElectron' }) {
  // Hidden checks must never read or write a configured production profile.
  if (temporary) return temporary;
  if (configured === undefined) return join(appData, name);
  if (typeof configured !== 'string' || !configured || !isAbsolute(configured))
    throw new Error('CAVO_ELECTRON_PROFILE_DIR 必须是独立应用数据目录的绝对路径');
  return resolve(configured);
}

module.exports = { profileDirectory };
