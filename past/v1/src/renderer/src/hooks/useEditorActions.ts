import { useCallback, type MutableRefObject } from 'react';
import type { SceneStore } from '../../../core/store';
import {
  AddObjectsCommand,
  ArrangeCommand,
  type ArrangeMode,
  BooleanCommand,
  DeleteObjectsCommand,
  MutateCommand,
  OffsetCommand,
  ReplaceGeometryCommand,
  TransformObjectsCommand,
  TranslateObjectsCommand,
  createObject,
} from '../../../core/commands';
import { fitTransformToBox, mirrorGeometry, worldBounds, type BoxTarget } from '../../../core/boxTransform';
import { unionBounds } from '../../../core/geometry';
import { geometryFromCircle, geometryFromRect, transformGeometry } from '../../../core/geometry';
import { regularPolygon, star } from '../../../core/shapes';
import {
  radialArrayCopies,
  squareArrayCopies,
  type RadialArrayParams,
  type SquareArrayParams,
} from '../../../core/arrayUtils';
import { DEFAULT_LASER, type Geometry2D, type SceneObject } from '../../../core/types';
import { runBoolean, runOffset } from '../../../worker/workerClient';
import { t } from '../../../shell/i18n';
import type { ToastKind } from '../ui-types';

interface EditorActionsArgs {
  store: SceneStore;
  selectionRef: MutableRefObject<string[]>;
  setSelection: (ids: string[]) => void;
  ensureGeometry: () => Promise<void>;
  show: (text: string, kind: ToastKind) => void;
}

export function useEditorActions(args: EditorActionsArgs) {
  // ensureGeometry 不再在此解构：几何引擎初始化已由 worker client（含 fallback）内部负责。
  const { store, selectionRef, setSelection, show } = args;

  const addRectangle = useCallback(() => {
    const count = store.scene.objects.size;
    const object = createObject(geometryFromRect(0, 0, 72, 42), {
      name: t('names.rectangle'),
      transform: { x: 90 + (count % 3) * 18, y: 100 + (count % 4) * 14, scaleX: 1, scaleY: 1, rotation: 0 },
    });
    store.execute(new AddObjectsCommand([object]));
    setSelection([object.id]);
  }, [setSelection, store]);

  const addCircle = useCallback(() => {
    const count = store.scene.objects.size;
    const object = createObject(geometryFromCircle(0, 0, 34), {
      name: t('names.circle'),
      transform: { x: 210 + (count % 3) * 14, y: 150 + (count % 4) * 12, scaleX: 1, scaleY: 1, rotation: 0 },
    });
    store.execute(new AddObjectsCommand([object]));
    setSelection([object.id]);
  }, [setSelection, store]);

  // R13：默认正五边形 / 五角星，插在画布中心。
  const addCentered = useCallback((geometry: Geometry2D, name: string) => {
    const { width, height } = store.scene.canvas;
    const object = createObject(geometry, {
      name,
      transform: { x: width / 2, y: height / 2, scaleX: 1, scaleY: 1, rotation: 0 },
    });
    store.execute(new AddObjectsCommand([object]));
    setSelection([object.id]);
  }, [setSelection, store]);

  const addPolygon = useCallback(() => addCentered(regularPolygon(5, 30), t('names.polygon')), [addCentered]);
  const addStar = useCallback(() => addCentered(star(5, 30, 12), t('names.star')), [addCentered]);

  const addSample = useCallback(() => {
    const objects = [
      createObject(geometryFromRect(0, 0, 110, 72), {
        name: t('names.frame'),
        transform: { x: 70, y: 70, scaleX: 1, scaleY: 1, rotation: 0 },
      }),
      createObject(geometryFromCircle(0, 0, 30), {
        name: t('names.lens'),
        transform: { x: 218, y: 138, scaleX: 1, scaleY: 1, rotation: 0 },
        laser: { ...DEFAULT_LASER, mode: 'engrave', power: 35, speed: 1800 },
      }),
      createObject(geometryFromRect(0, 0, 44, 88), {
        name: t('names.rail'),
        transform: { x: 268, y: 240, scaleX: 1, scaleY: 1, rotation: 28 },
        laser: { ...DEFAULT_LASER, mode: 'cut', power: 70, speed: 900 },
      }),
    ];
    store.execute(new AddObjectsCommand(objects, 'Add sample'));
    setSelection(objects.map((object) => object.id));
    show(t('toast.demoAdded'), 'ok');
  }, [setSelection, show, store]);

  const deleteSelection = useCallback(() => {
    if (selectionRef.current.length === 0) return;
    store.execute(new DeleteObjectsCommand([...selectionRef.current]));
    setSelection([]);
  }, [selectionRef, setSelection, store]);

  const offsetSelection = useCallback(async (delta: number) => {
    const ids = [...selectionRef.current];
    if (ids.length === 0) return;
    // 异步算（Worker，不卡 UI）+ 同步落库。offset 在对象本地坐标系做（与原行为一致）。
    const precomputed = new Map<string, Geometry2D>();
    for (const id of ids) {
      const object = store.scene.objects.get(id);
      if (!object) continue;
      precomputed.set(id, await runOffset(object.geometry, delta));
    }
    store.execute(new OffsetCommand(ids, delta, precomputed));
  }, [selectionRef, store]);

  const booleanSelection = useCallback(async (operation: 'union' | 'intersect' | 'difference') => {
    const ids = [...selectionRef.current];
    if (ids.length < 2) return;
    // 异步算布尔（Worker）：传各对象世界坐标几何；结果世界坐标，落库建结果对象。
    const geometries = ids
      .map((id) => store.scene.objects.get(id))
      .filter((object): object is NonNullable<typeof object> => Boolean(object))
      .map((object) => transformGeometry(object.geometry, object.transform));
    const result = geometries.length >= 2 ? await runBoolean(geometries, operation) : null;
    const command = new BooleanCommand(ids, operation, result ?? undefined);
    store.execute(command);
    setSelection(command.resultId ? [command.resultId] : []);
  }, [selectionRef, setSelection, store]);

  const arrange = useCallback((mode: ArrangeMode) => {
    if (selectionRef.current.length === 0) return;
    store.execute(new ArrangeCommand([...selectionRef.current], mode));
  }, [selectionRef, store]);

  const selectedSources = useCallback((): SceneObject[] => {
    return selectionRef.current
      .map((id) => store.scene.objects.get(id))
      .filter((object): object is SceneObject => Boolean(object));
  }, [selectionRef, store]);

  /**
   * 阵列：算副本（纯函数）→ 一次 AddObjectsCommand 原子加入，一步可撤销。
   * 返回新增副本数（供 toast / 批量加工复用）。
   */
  const squareArray = useCallback((params: SquareArrayParams): number => {
    const sources = selectedSources();
    if (sources.length === 0) return 0;
    const copies = squareArrayCopies(sources, params);
    if (copies.length === 0) return 0;
    store.execute(new AddObjectsCommand(copies, 'Square array'));
    return copies.length;
  }, [selectedSources, store]);

  const radialArray = useCallback((params: RadialArrayParams): number => {
    const sources = selectedSources();
    if (sources.length === 0) return 0;
    const copies = radialArrayCopies(sources, params);
    if (copies.length === 0) return 0;
    store.execute(new AddObjectsCommand(copies, 'Radial array'));
    return copies.length;
  }, [selectedSources, store]);

  const toggleLayer = useCallback((id: string) => {
    store.execute(new MutateCommand('Toggle layer visibility', (project) => {
      const layer = project.scene.layers.find((item) => item.id === id);
      if (layer) layer.visible = !layer.visible;
    }));
  }, [store]);

  const renameObject = useCallback((id: string, name: string) => {
    store.execute(new MutateCommand('Rename', (project) => {
      const current = project.scene.objects.get(id);
      if (current) current.name = name;
    }));
  }, [store]);

  const moveToLayer = useCallback((id: string, layerId: string) => {
    store.execute(new MutateCommand('Move to layer', (project) => {
      const current = project.scene.objects.get(id);
      if (current) current.layerId = layerId;
    }));
  }, [store]);

  const transformObject = useCallback((id: string, field: 'x' | 'y' | 'scaleX' | 'scaleY' | 'rotation', value: number) => {
    store.execute(new TransformObjectsCommand([id], { [field]: value }));
  }, [store]);

  /**
   * 上下文栏的 X/Y/W/H（mm，世界包围盒）。单选：位置与尺寸；多选：整体平移到目标位置。
   */
  const setSelectionBox = useCallback((target: BoxTarget) => {
    const sources = selectedSources();
    if (sources.length === 0) return;
    if (sources.length === 1) {
      store.execute(new TransformObjectsCommand([sources[0].id], fitTransformToBox(sources[0], target)));
      return;
    }
    const bounds = unionBounds(sources.map(worldBounds));
    const dx = target.x === undefined ? 0 : target.x - bounds.x;
    const dy = target.y === undefined ? 0 : target.y - bounds.y;
    if (dx === 0 && dy === 0) return;
    store.execute(new TranslateObjectsCommand(sources.map((object) => object.id), dx, dy));
  }, [selectedSources, store]);

  const flipSelection = useCallback((axis: 'horizontal' | 'vertical') => {
    const sources = selectedSources();
    if (sources.length === 0) return;
    const geometries = new Map(sources.map((object) => [object.id, mirrorGeometry(object.geometry, axis)]));
    store.execute(new ReplaceGeometryCommand([...geometries.keys()], geometries, axis === 'horizontal' ? 'Flip horizontal' : 'Flip vertical'));
  }, [selectedSources, store]);

  return {
    addRectangle,
    addCircle,
    addPolygon,
    addStar,
    addSample,
    deleteSelection,
    offsetSelection,
    booleanSelection,
    arrange,
    squareArray,
    radialArray,
    toggleLayer,
    renameObject,
    moveToLayer,
    transformObject,
    setSelectionBox,
    flipSelection,
  };
}
