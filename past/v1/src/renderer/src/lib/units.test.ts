import { describe, expect, it } from 'vitest';
import { speedFromDisplay, speedToDisplay } from './units';

describe('speed display units (D1)', () => {
  it('shows stored mm/min as mm/s and stores typed mm/s as mm/min', () => {
    expect(speedToDisplay(1200)).toBe(20);
    expect(speedToDisplay(2500)).toBe(41.7);
    expect(speedFromDisplay(16)).toBe(960);
    expect(speedFromDisplay(20)).toBe(1200);
  });
});
