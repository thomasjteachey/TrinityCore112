"""Offscreen OpenGL preview of a batch list from a camera (moderngl)."""
import math

import moderngl
import numpy as np
from PIL import Image

import bake
import wowdata as W

VS = """
#version 330
uniform mat4 mvp;
in vec3 in_pos; in vec3 in_nrm; in vec2 in_uv; in vec3 in_col;
out vec2 uv; out vec3 nrm; out vec3 col; out vec3 wpos;
void main(){ gl_Position = mvp*vec4(in_pos,1.0); uv=in_uv; nrm=in_nrm; col=in_col; wpos=in_pos; }
"""
FS = """
#version 330
uniform sampler2D tex; uniform int mode; uniform float aref; uniform vec3 sun;
uniform vec3 amb; uniform vec3 suncol; uniform int lit; uniform int twos;
uniform vec3 eye; uniform vec3 haze; uniform float hazek;
in vec2 uv; in vec3 nrm; in vec3 col; in vec3 wpos; out vec4 f;
void main(){
  vec4 t = texture(tex, uv);
  if (mode==1 && t.a < aref) discard;
  vec3 c = t.rgb * col;
  if (lit==1){ float d = dot(normalize(nrm), sun); if (twos==1) d = abs(d); c *= amb + suncol*max(d,0.0); }
  float dist = length(wpos-eye);
  c = mix(c, haze, 1.0-exp(-dist*hazek));
  f = vec4(c, mode==2 ? t.a : 1.0);
}
"""
SKY_VS = """#version 330
in vec2 p; out float y; void main(){ gl_Position=vec4(p,0.999,1); y=p.y; }"""
SKY_FS = """#version 330
uniform vec3 top; uniform vec3 bot; in float y; out vec4 f;
void main(){ float t=clamp(y*0.5+0.5,0.,1.); f=vec4(mix(bot,top,pow(t,0.8)),1); }"""


ID_VS = """
#version 330
uniform mat4 mvp;
in vec3 in_pos; in vec2 in_uv; out vec2 uv;
void main(){ gl_Position = mvp*vec4(in_pos,1.0); uv=in_uv; }
"""
ID_FS = """
#version 330
uniform sampler2D tex; uniform int akey; uniform int oid; in vec2 uv; out vec4 f;
void main(){
  if (akey==1 && texture(tex, uv).a < 0.5) discard;
  f = vec4(float(oid & 255)/255.0, float((oid>>8)&255)/255.0, float((oid>>16)&255)/255.0, 1.0);
}
"""


def look_at(eye, target, up=(0, 0, 1)):
    eye, target, up = map(lambda v: np.array(v, np.float64), (eye, target, up))
    f = target - eye; f /= np.linalg.norm(f)
    s = np.cross(f, up); s /= np.linalg.norm(s)
    u = np.cross(s, f)
    M = np.eye(4)
    M[0, :3], M[1, :3], M[2, :3] = s, u, -f
    M[:3, 3] = -M[:3, :3] @ eye
    return M


def perspective(vfov, aspect, near, far):
    f = 1 / math.tan(vfov / 2)
    return np.array([[f / aspect, 0, 0, 0], [0, f, 0, 0],
                     [0, 0, (far + near) / (near - far), 2 * far * near / (near - far)],
                     [0, 0, -1, 0]])


def vfov_from_diag(diag, aspect):
    return 2 * math.atan(math.tan(diag / 2) / math.sqrt(1 + aspect * aspect))


class Renderer:
    def __init__(self):
        self.ctx = moderngl.create_standalone_context()
        self.prog = self.ctx.program(vertex_shader=VS, fragment_shader=FS)
        self.sky = self.ctx.program(vertex_shader=SKY_VS, fragment_shader=SKY_FS)
        self.texcache = {}

    def gltex(self, key, arr=None):
        if key in self.texcache:
            return self.texcache[key]
        if arr is None:
            arr = W.texture(key, 512)
            if arr is None:
                arr = np.ones((4, 4, 4), np.float32)
        if arr.shape[2] == 3:
            arr = np.concatenate([arr, np.ones(arr.shape[:2] + (1,), np.float32)], -1)
        a8 = (np.clip(arr, 0, 1) * 255).astype(np.uint8)
        t = self.ctx.texture((a8.shape[1], a8.shape[0]), 4, a8.tobytes())
        t.build_mipmaps()
        t.filter = (moderngl.LINEAR_MIPMAP_LINEAR, moderngl.LINEAR)
        t.anisotropy = 16.0
        self.texcache[key] = t
        return t

    def id_pass(self, draws, eye, target, size, diag_fov, near=1.0, far=3000.0):
        """Pixel count per draw['oid'] (opaque + alpha-key occlude; blended
        surfaces do not). Returns {oid: pixels}."""
        if not hasattr(self, "idprog"):
            self.idprog = self.ctx.program(vertex_shader=ID_VS, fragment_shader=ID_FS)
        w, h = size
        fbo = self.ctx.framebuffer(color_attachments=[self.ctx.renderbuffer((w, h), 4)],
                                   depth_attachment=self.ctx.depth_renderbuffer((w, h)))
        fbo.use()
        self.ctx.viewport = (0, 0, w, h)
        fbo.clear(1, 1, 1, 1)
        self.ctx.enable(moderngl.DEPTH_TEST)
        self.ctx.disable(moderngl.BLEND)
        self.ctx.disable(moderngl.CULL_FACE)
        aspect = w / h
        P = perspective(vfov_from_diag(diag_fov, aspect), aspect, near, far)
        mvp = (P @ look_at(eye, target)).T.astype("f4")
        pr = self.idprog
        pr["mvp"].write(mvp.tobytes())
        for d in sorted(draws, key=lambda d: d["blend"] >= 2):
            vbo = self.ctx.buffer(np.hstack([d["pos"], d["uv"]]).astype("f4").tobytes())
            ibo = self.ctx.buffer(d["idx"].astype("i4").tobytes())
            vao = self.ctx.vertex_array(pr, [(vbo, "3f 2f", "in_pos", "in_uv")], ibo)
            self.gltex(d["texkey"], d.get("texarr")).use(0)
            pr["akey"].value = 1 if d["blend"] >= 1 else 0
            pr["oid"].value = d["oid"]
            self.ctx.depth_mask = d["blend"] < 2
            vao.render()
            vao.release(); vbo.release(); ibo.release()
        self.ctx.depth_mask = True
        raw = np.frombuffer(fbo.read(components=4), np.uint8).reshape(h, w, 4)
        ids = raw[..., 0].astype(np.int64) | (raw[..., 1].astype(np.int64) << 8) | (raw[..., 2].astype(np.int64) << 16)
        fbo.release()
        u, c = np.unique(ids, return_counts=True)
        return {int(a): int(b) for a, b in zip(u, c) if a != 0xFFFFFF}

    def render(self, draws, eye, target, size, diag_fov, out, sky=((0.36, 0.55, 0.85), (0.80, 0.86, 0.92)),
               haze=(0.75, 0.82, 0.90), hazek=0.0008, near=1.0, far=3000.0, ss=2):
        w, h = size
        W2, H2 = w * ss, h * ss
        fbo = self.ctx.framebuffer(color_attachments=[self.ctx.texture((W2, H2), 4)],
                                   depth_attachment=self.ctx.depth_texture((W2, H2)))
        fbo.use()
        self.ctx.viewport = (0, 0, W2, H2)
        fbo.clear(0, 0, 0, 1)
        # sky
        self.ctx.disable(moderngl.DEPTH_TEST)
        q = self.ctx.buffer(np.array([-1, -1, 1, -1, -1, 1, 1, 1], np.float32).tobytes())
        self.sky["top"].value = sky[0]; self.sky["bot"].value = sky[1]
        self.ctx.vertex_array(self.sky, [(q, "2f", "p")]).render(moderngl.TRIANGLE_STRIP)
        self.ctx.enable(moderngl.DEPTH_TEST)
        aspect = w / h
        P = perspective(vfov_from_diag(diag_fov, aspect), aspect, near, far)
        V = look_at(eye, target)
        mvp = (P @ V).T.astype("f4")
        pr = self.prog
        pr["mvp"].write(mvp.tobytes())
        pr["sun"].value = tuple(bake.SUN)
        pr["amb"].value = tuple(bake.AMB_COL)
        pr["suncol"].value = tuple(bake.SUN_COL)
        pr["eye"].value = tuple(eye)
        pr["haze"].value = tuple(haze)
        pr["hazek"].value = hazek
        pr["aref"].value = 0.5
        order = sorted(draws, key=lambda d: d["blend"] >= 2)
        for d in order:
            n = len(d["pos"])
            col = d.get("col")
            if col is None:
                col = np.ones((n, 3), np.float32)
            data = np.hstack([d["pos"], d["nrm"], d["uv"], col]).astype("f4")
            vbo = self.ctx.buffer(data.tobytes())
            ibo = self.ctx.buffer(d["idx"].astype("i4").tobytes())
            vao = self.ctx.vertex_array(pr, [(vbo, "3f 3f 2f 3f", "in_pos", "in_nrm", "in_uv", "in_col")], ibo)
            t = self.gltex(d["texkey"], d.get("texarr"))
            t.repeat_x, t.repeat_y = d.get("wrap", (True, True))
            t.use(0)
            mode = 0 if d["blend"] == 0 else 1 if d["blend"] == 1 else 2
            pr["mode"].value = mode
            pr["lit"].value = 0 if d.get("unlit") else 1
            pr["twos"].value = 1 if d.get("two_sided") else 0
            if mode == 2:
                self.ctx.enable(moderngl.BLEND)
                if d["blend"] == 4:
                    self.ctx.blend_func = moderngl.SRC_ALPHA, moderngl.ONE
                else:
                    self.ctx.blend_func = moderngl.SRC_ALPHA, moderngl.ONE_MINUS_SRC_ALPHA
                self.ctx.depth_mask = False
            else:
                self.ctx.disable(moderngl.BLEND)
                self.ctx.depth_mask = True
            vao.render()
            vao.release(); vbo.release(); ibo.release()
        self.ctx.depth_mask = True
        self.ctx.disable(moderngl.BLEND)
        img = Image.frombytes("RGBA", (W2, H2), fbo.color_attachments[0].read()).transpose(Image.FLIP_TOP_BOTTOM)
        img = img.convert("RGB").resize((w, h), Image.LANCZOS)
        fbo.release()
        if out:
            img.save(out)
        return img
