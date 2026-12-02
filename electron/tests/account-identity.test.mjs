import assert from 'node:assert/strict';
import test from 'node:test';
import { AccountService } from '../services/cloud/account.mjs';
import { cloudConfig, cloudFixture } from './helpers/cloud.mjs';

function bindSession(userId, exp = Math.floor(Date.now() / 1000) + 3600) {
  const header = Buffer.from(JSON.stringify({ alg: 'EdDSA' })).toString('base64url');
  const payload = Buffer.from(JSON.stringify({ sub: userId, exp })).toString('base64url');
  return { token: `${header}.${payload}.fixture-signature`, userId, exp };
}

test('fresh login reuses only the saved app identity for the same service user', async () => {
  const { secureStore } = cloudFixture();
  let userId = 'account-a';
  const makeAccount = () => {
    const account = new AccountService({ config: { ...cloudConfig, sessionOnly: false }, secureStore });
    account.user = {
      async call() {
        if (!userId) throw new Error('login failed');
        return { token: bindSession(userId).token, user_id: userId };
      },
    };
    return account;
  };
  const credentials = { name: 'account', password: 'fixture' };
  const initial = makeAccount();
  await initial.login(credentials);
  const identity = await initial.ensureIdentity();
  const expired = bindSession(userId, 1);
  await secureStore('write', initial.key(), { version: 1, session: expired, identity });

  const restarted = makeAccount();
  userId = '';
  await assert.rejects(restarted.login(credentials), /login failed/);
  assert.equal(restarted.public().authenticated, false);
  assert.equal(restarted.public().identityReady, false);
  assert.deepEqual((await secureStore('read', initial.key())).identity, identity);

  userId = 'account-a';
  await restarted.login(credentials);
  assert.deepEqual(await restarted.ensureIdentity(), identity);

  userId = 'account-b';
  await restarted.login(credentials);
  assert.equal(restarted.public().identityReady, false);
  assert.notEqual((await restarted.ensureIdentity()).app_id, identity.app_id);
});
