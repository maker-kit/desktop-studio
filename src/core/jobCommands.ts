import type { CanvasMaterial, Command, ProjectState } from './types';
import { isIdentityAdjust, type ImageAdjustOps } from './imageOps';
import { DEFAULT_LASER } from './types';
import { MutateCommand } from './commands';
import { applyMaterial, materialById, UNKNOWN_MATERIAL_ID } from './material';
import { hasExplicitLaser } from './preflight';

// 加工上下文命令族（R4 执行开关、R5 工程材料）。与几何/排布命令分开，避免 commands.ts 膨胀。

export class SetObjectOutputCommand implements Command {
  private inner: Command;

  constructor(ids: string[], output: boolean) {
    this.inner = new MutateCommand(output ? 'Enable output' : 'Disable output', (project) => {
      for (const id of ids) {
        const object = project.scene.objects.get(id);
        if (!object) continue;
        if (output) delete object.output;
        else object.output = false;
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

/**
 * 设定工程材料与厚度；同一步内为“未显式设参”的对象填入该材料的推荐参数（一次撤销）。
 * 已显式设参的对象与图层不被覆盖。未知材料只记录选择与厚度，不改参数。
 */
export class SetCanvasMaterialCommand implements Command {
  private inner: Command;

  constructor(material: CanvasMaterial) {
    this.inner = new MutateCommand('Set material', (project) => {
      const preset = materialById(material.id);
      const known = preset && preset.id !== UNKNOWN_MATERIAL_ID;
      // 未知材料且无厚度 = 恢复缺省（不写字段）；否则记录选择与厚度。
      if (!known && material.thickness === undefined) delete project.scene.canvas.material;
      else project.scene.canvas.material = { id: known ? material.id : UNKNOWN_MATERIAL_ID, ...(material.thickness !== undefined ? { thickness: material.thickness } : {}) };
      if (!known) return;
      for (const object of project.scene.objects.values()) {
        if (hasExplicitLaser(project, object)) continue;
        object.laser = applyMaterial({ ...DEFAULT_LASER }, preset, DEFAULT_LASER.mode);
      }
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

/** 设定位图对象的图像调节（R9b）；全缺省即删除字段。源资产不改。 */
export class SetImageAdjustCommand implements Command {
  private inner: Command;

  constructor(id: string, ops: ImageAdjustOps) {
    this.inner = new MutateCommand('Adjust image', (project) => {
      const object = project.scene.objects.get(id);
      if (!object) return;
      if (isIdentityAdjust(ops)) delete object.imageAdjust;
      else object.imageAdjust = { ...ops };
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

/** 设定导出 G-code 方言（工程属性，随 .cavo 保存）。 */
export class SetGcodeDialectCommand implements Command {
  private inner: Command;

  constructor(dialect: 'standard' | 'xtool') {
    this.inner = new MutateCommand('Set G-code dialect', (project) => {
      if (dialect === 'standard') delete project.scene.canvas.gcodeDialect;
      else project.scene.canvas.gcodeDialect = dialect;
    });
  }

  apply(project: ProjectState): void {
    this.inner.apply(project);
  }

  invert(): Command {
    return this.inner.invert();
  }
}

export function canvasMaterialId(project: ProjectState): string {
  return project.scene.canvas.material?.id ?? UNKNOWN_MATERIAL_ID;
}
