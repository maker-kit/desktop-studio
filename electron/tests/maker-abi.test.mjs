import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import test from 'node:test';

const electronRoot = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const workspace = resolve(electronRoot, '../../..');
const require = createRequire(import.meta.url);
const native = require(join(electronRoot, 'build/cavo-native.node'));
const extension = process.platform === 'darwin' ? 'dylib' : 'so';
const runtime = native.create(
  process.env.CAVO_MAKER_SDK_LIBRARY
    || join(workspace, `maker-kit/maker-sdk/target/release/libmaker_sdk.${extension}`),
  process.env.CAVO_MAKO_CORE_LIBRARY
    || join(workspace, `mako-kit/mako-core/target/release/libmako_core.${extension}`),
  process.env.CAVO_IOT_APP_LIBRARY
    || join(workspace, `iot-kit/sdk/target/release/libiot_app_ffi.${extension}`),
);

function call(method, handle = 0, request = {}) {
  const result = native.call(runtime, 'maker', method, handle, JSON.stringify(request));
  return { handle: result.handle, value: result.json ? JSON.parse(result.json) : null };
}

test('native Maker capability discovery exposes actual transaction semantics', () => {
  const { value } = call('capabilities');
  assert.equal(value.schemaVersion, 1);
  const history = value.project.transactionHistory;
  assert.equal(history.sessionLocal, true);
  assert.ok(history.checkpointKinds.includes('generateFurniture'));
  assert.ok(history.actions.includes('undoTransaction'));
  assert.ok(history.actions.includes('redoTransaction'));
  assert.equal(history.hostEditReplay, 'preserve-matching-redo-checkpoint');
});

test('native candidates preserve source, reject stale edits, undo/redo, and reopen', async (t) => {
  const directory = await mkdtemp(join(tmpdir(), 'cavo-electron-maker-abi-'));
  const handles = new Set();
  const open = (root, create) => {
    const { handle } = call('open', 0, { schemaVersion: 1, root, create });
    assert.ok(Number.isSafeInteger(handle) && handle > 0);
    handles.add(handle);
    return handle;
  };
  const release = (handle) => {
    call('releaseProject', handle);
    handles.delete(handle);
  };
  try {
    const source = open(join(directory, 'source'), true);
    const candidateRoot = join(directory, 'candidate');
    const candidate = open(candidateRoot, true);
    const before = call('scene', source).value;
    const originalCandidate = call('scene', candidate).value;
    let generated;
    let generatedScene;

    await t.test('generation writes only the independent candidate', () => {
      generated = call('generateFurniture', candidate, {
        schemaVersion: 1,
        expectedRevision: originalCandidate.revision,
        params: {
          tableLengthMm: 1200, tableWidthMm: 700, tableHeightMm: 740,
          materialThicknessMm: 18, sheetLengthMm: 2440, sheetWidthMm: 1220,
          tenonWidthMm: 60, legEdgeInsetMm: 70, railHeightMm: 160, layoutGapMm: 20,
        },
      }).value;
      assert.equal(generated.partCount, 5);
      assert.equal(generated.undoCheckpoint, true);
      assert.equal(generated.transactionKind, 'generateFurniture');
      assert.ok(generated.checkpointId);
      assert.deepEqual(call('scene', source).value, before);
      generatedScene = call('scene', candidate).value;
      assert.equal(generatedScene.scene.space3d.definitions.length, 5);
      assert.equal(generatedScene.scene.objects.length, 5);
    });

    await t.test('stale revision error preserves the native status and candidate', () => {
      assert.throws(() => call('apply', candidate, {
        schemaVersion: 1,
        expectedRevision: originalCandidate.revision,
        edits: [{ kind: 'setProjectTitle', title: 'stale write must fail' }],
      }), /maker:3:/);
      assert.deepEqual(call('scene', candidate).value, generatedScene);
    });

    await t.test('SDK undo and redo restore the same geometry and stable identities', () => {
      const undo = call('apply', candidate, {
        schemaVersion: 1, expectedRevision: generated.revision,
        action: 'undoTransaction', expectedCheckpointId: generated.checkpointId,
      }).value;
      const undone = call('scene', candidate).value;
      assert.equal(undone.revision, undo.revision);
      assert.deepEqual(undone.scene.objects, originalCandidate.scene.objects);
      const redo = call('apply', candidate, {
        schemaVersion: 1, expectedRevision: undo.revision,
        action: 'redoTransaction', expectedCheckpointId: generated.checkpointId,
      }).value;
      const redone = call('scene', candidate).value;
      assert.equal(redone.revision, redo.revision);
      assert.ok(redone.revision > generatedScene.revision);
      assert.deepEqual(redone.scene, generatedScene.scene);
    });

    await t.test('saved candidate reopens through a fresh native handle', () => {
      const current = call('scene', candidate).value;
      const saved = call('save', candidate, {
        schemaVersion: 1, expectedRevision: current.revision,
      }).value;
      release(candidate);
      assert.throws(() => call('scene', candidate), /Invalid or released native handle/);
      const reopened = open(candidateRoot, false);
      assert.notEqual(reopened, candidate);
      const restored = call('scene', reopened).value;
      // SDK revisions belong to a live handle. Persisted identity is the HEAD
      // token; reopening starts a new revision scope with the same content.
      assert.equal(restored.revision, originalCandidate.revision);
      assert.ok(saved.headToken);
      assert.equal(restored.headToken, saved.headToken);
      assert.deepEqual(restored.scene, current.scene);
      assert.deepEqual(call('scene', source).value, before);
    });
  } finally {
    try {
      for (const handle of handles) release(handle);
    } finally {
      await rm(directory, { recursive: true, force: true });
    }
  }
});
