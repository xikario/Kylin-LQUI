#include "GlassCorners.h"
#include "LiquidMaterial.h"
#include "LiquidOpticsRenderer.h"
#include "ShapeField.h"
#include "../../effects/EffectsPolicy.h"
#include <QDebug>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QThread>
#include <QElapsedTimer>
#include <QFile>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QPainter>
#include <QPainterPath>
#include <QVector2D>
#include <QVector4D>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>

namespace {
// Body diffusion (~7 logical pixels). Keep colour and large features intact.
// The optical rim gets a separate, nearly clear texture below.
using LiquidMaterial::diffuse;

QByteArray resource(const char *path)
{
    QFile file(QString::fromLatin1(path));
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.readAll();
}

QImage packedRgba(const QImage &src)
{
    QImage rgba = (src.format() == QImage::Format_RGBA8888)
        ? src : src.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.bytesPerLine() == rgba.width() * 4) return rgba;
    QImage packed(rgba.size(), QImage::Format_RGBA8888);
    const int row = rgba.width() * 4;
    for (int y = 0; y < rgba.height(); ++y)
        std::memcpy(packed.scanLine(y), rgba.constScanLine(y), size_t(row));
    return packed;
}

} // namespace

// GUI-thread-only resources. No live rendering loop and no retained screen
// input textures: only context, linked program and reusable output FBO.
class LiquidOpticsRenderer::Backend {
public:
    struct TextureSlot {
        GLuint id = 0;
        QSize size;
        qint64 uploadedKey = 0;

        bool upload(QOpenGLFunctions *gl, const QImage &src, int maxTextureSize) {
            if (src.isNull() || src.width() <= 0 || src.height() <= 0
                || src.width() > maxTextureSize || src.height() > maxTextureSize) {
                return false;
            }
            const qint64 key = src.cacheKey();
            if (id != 0 && size == src.size() && uploadedKey == key && key != 0) {
                return true;
            }
            for (int i = 0; i < 32 && gl->glGetError() != GL_NO_ERROR; ++i) {}
            const QImage rgba = packedRgba(src);
            if (id == 0) {
                gl->glGenTextures(1, &id);
                gl->glBindTexture(GL_TEXTURE_2D, id);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            } else {
                gl->glBindTexture(GL_TEXTURE_2D, id);
            }
            gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            if (size != rgba.size()) {
                size = rgba.size();
                gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, size.width(), size.height(),
                                 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.constBits());
            } else {
                gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size.width(), size.height(),
                                    GL_RGBA, GL_UNSIGNED_BYTE, rgba.constBits());
            }
            if (gl->glGetError() != GL_NO_ERROR) {
                uploadedKey = 0;
                destroy(gl);
                return false;
            }
            uploadedKey = key;
            return true;
        }

        void bind(QOpenGLFunctions *gl, GLenum unit) const {
            gl->glActiveTexture(unit);
            gl->glBindTexture(GL_TEXTURE_2D, id);
        }

        void destroy(QOpenGLFunctions *gl) {
            if (id != 0) {
                gl->glDeleteTextures(1, &id);
                id = 0;
                size = {};
                uploadedKey = 0;
            }
        }
    };

    static std::shared_ptr<Backend> acquire() {
        Q_ASSERT(QCoreApplication::instance() &&
                 QThread::currentThread() == QCoreApplication::instance()->thread());
        // Weak ownership releases every GL object when the last renderer dies,
        // while QApplication and its display connection still exist.
        static std::weak_ptr<Backend> shared;
        auto backend = shared.lock();
        if (!backend) {
            backend = std::make_shared<Backend>();
            shared = backend;
        }
        return backend;
    }
    ~Backend() {
        const bool current=context.isValid() && context.makeCurrent(&surface);
        if (current) {
            auto *gl = context.functions();
            sourceSlot.destroy(gl);
            shapeSlot.destroy(gl);
        }
        framebuffer.reset();
        kawaseCache.clear();
        programStorage.reset();
        kawaseDownProgram.reset();
        kawaseUpProgram.reset();
        if (current) context.doneCurrent();
    }

    static constexpr qint64 SlowFrameMs = 1500;
    // The first frames compile shaders and upload textures; on weak GPUs and
    // software GL they routinely exceed SlowFrameMs without any driver stall.
    static constexpr int WarmupFrames = 3;
    int renderedFrames = 0;
    // Only real desktop sessions report; offscreen/minimal test platforms never
    // touch the health file (it is also per-DISPLAY, see EffectsPolicy.h).
    static void reportTrouble(const char *kind, bool severe) {
        if (QGuiApplication::platformName() != QLatin1String("xcb")) return;
        qWarning() << "[LiquidGlass] reporting" << kind << "to session effects health";
        LquiEffects::reportFailure(QStringLiteral("liquid-glass"), QString::fromLatin1(kind), severe);
    }
    QImage render(const QImage &source, const QRect &pixels, QSize logical, qreal dpr,
                  float radius, const QImage &shape, const LiquidOpticsRenderer &material,
                  int control, QVector2D smoke) {
        if (!attempted) {
            QElapsedTimer elapsed; elapsed.start();
            attempted=true; ready=initialize();
            if (qEnvironmentVariableIsSet("UKUI_FENCES_STARTUP_TRACE"))
                qInfo() << "[FencesStartup] widget-gl-initialized" << elapsed.elapsed() << "ms" << ready;
            // No GL here: every process should stop retrying for this session.
            if (!ready) reportTrouble("gpu-init-failed", true);
        }
        if (!ready || !context.makeCurrent(&surface)) return {};
        QElapsedTimer frame; frame.start();
        const QImage result=draw(source, pixels, logical, dpr, radius, shape, material, control, smoke);
        context.doneCurrent();
        if (result.isNull()) reportTrouble("gpu-render-failed", false);
        else if (++renderedFrames > WarmupFrames && frame.elapsed() > SlowFrameMs)
            reportTrouble("gpu-slow", false); // driver stall after warm-up
        return result;
    }

private:
    bool initialize() {
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(2,1);
        context.setFormat(format);
        if (!context.create()) return false;
        surface.setFormat(context.format());
        surface.create();
        if (!surface.isValid() || !context.makeCurrent(&surface)) return false;
        context.functions()->initializeOpenGLFunctions();
        GLint detectedMax = 0;
        context.functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &detectedMax);
        maxTextureSize = detectedMax > 0 ? qMax(1024, int(detectedMax)) : 4096;
        programStorage=std::make_unique<QOpenGLShaderProgram>();
        auto &program=*programStorage;
    const QByteArray vertex =
        "#version 120\nattribute vec2 aPosition; varying vec2 uv;\n"
        "void main(){uv=vec2(aPosition.x*0.5+0.5,0.5-aPosition.y*0.5); gl_Position=vec4(aPosition,0.0,1.0);}";
    const QByteArray kawaseVertex =
        "#version 120\nattribute vec2 aPosition; varying vec2 uv;\n"
        "void main(){uv=(aPosition+1.0)*0.5; gl_Position=vec4(aPosition,0.0,1.0);}";
    QByteArray upstream=resource(":/liquid-optics/glass.glsl");
    const QByteArray snells=resource(":/liquid-optics/snells-glass.glsl");
    if (upstream.isEmpty() || snells.isEmpty()) {
        qWarning() << "[NextKdeGlass] missing upstream shader resource";
        context.doneCurrent();
        return false;
    }
    const auto patch = [&upstream](const QByteArray &anchor, const QByteArray &replacement) {
        const QByteArray original = upstream;
        upstream.replace(anchor, replacement);
        if (upstream != original) return true;
        qWarning() << "[NextKdeGlass] required shader patch failed for anchor:" << anchor;
        return false;
    };
    if (!patch("#include \"snells-glass.glsl\"", snells)
        || !patch("float roundedRectangleDist(", "float roundedBoxDist(")
        || !patch("vec2 gradSdRoundedBox(", "vec2 boxGradient(")
        || !patch("processSnellSample(texUnit, uv,", "processSnellSample(texUnit, sourceUv,")
        || !patch("clamp(baseUv + shiftG, 0.0, 1.0)", "clamp(baseUv + vec2(shiftG.x, -shiftG.y), 0.0, 1.0)")
        || !patch("clamp(baseUv + shiftR, 0.0, 1.0)", "clamp(baseUv + vec2(shiftR.x, -shiftR.y), 0.0, 1.0)")
        || !patch("clamp(baseUv + shiftB, 0.0, 1.0)", "clamp(baseUv + vec2(shiftB.x, -shiftB.y), 0.0, 1.0)")) {
        context.doneCurrent();
        return false;
    }
    const QByteArray fragment = QByteArray(
        "#version 120\n#define texture texture2D\n"
        "uniform sampler2D texUnit; uniform sampler2D bodyUnit; uniform sampler2D sourceUnit; varying vec2 uv;\n"
        "uniform vec2 halfpixel; uniform float viewportScale; uniform vec2 sourceUvMin; uniform vec2 sourceUvMax; uniform float clarityAmount;\n"
        "uniform vec2 panelSize; uniform float panelRadius; uniform int controlMode;\n"
        "uniform float lightSurface; uniform float shadeStrength; uniform float highlightStrength; uniform float chromaStrength; uniform float liquidStrength;\n"
        "uniform vec4 ambientTint; uniform int grainEnabled; uniform int preciseCorners;\n"
        "uniform sampler2D shapeUnit; uniform int shaped; uniform int surfaceFinish; uniform vec2 adaptiveSmoke;\n"
        "vec2 sourceUv;\n"
        "float roundedRectangleDist(vec2 p,vec2 b,vec4 r);\n"
        "vec2 gradSdRoundedBox(vec2 p,vec2 b,float r);\n") + upstream + R"GLSL(
float contourDistance(vec2 position) {
    vec2 opticalUv=clamp(position/panelSize+0.5,0.0,1.0);
    vec2 encoded=texture2D(shapeUnit,vec2(opticalUv.x,1.0-opticalUv.y)).rg;
    return (dot(encoded,vec2(65280.0,255.0))-32768.0)/64.0;
}
float roundedRectangleDist(vec2 p,vec2 b,vec4 r) {
    return shaped>0 ? contourDistance(p) : roundedBoxDist(p,b,r);
}
vec2 gradSdRoundedBox(vec2 p,vec2 b,float r) {
    if(shaped==0) return boxGradient(p,b,r);
    return vec2(contourDistance(p+vec2(1.0,0.0))-contourDistance(p-vec2(1.0,0.0)),
                contourDistance(p+vec2(0.0,1.0))-contourDistance(p-vec2(0.0,1.0)))*0.5;
}
void main() {
    sourceUv=mix(sourceUvMin,sourceUvMax,uv);
    vec2 halfSize=panelSize*0.5;
    vec2 position=vec2(uv.x,1.0-uv.y)*panelSize-halfSize;
    vec4 radii=vec4(panelRadius);
    float d=roundedRectangleDist(position,halfSize,radii);
    float aa = 1.0 / max(viewportScale, 1.0);
    // Preserve upstream Snell optics but separate them from diffuse content.
    float inside=max(-d,0.0);
    float edgeFactor=1.0-clamp(inside/edgeSizePixels,0.0,1.0);
    float concave=1.0-sqrt(max(0.0,1.0-pow(smoothstep(0.0,1.0,edgeFactor),refractionNormalPow)));
    vec4 normalRadii=clamp(radii*2.0,min(64.0,min(halfSize.x,halfSize.y)),min(128.0,min(halfSize.x,halfSize.y)));
    if(controlMode>0)
        normalRadii=vec4(min(panelRadius*1.5,min(halfSize.x,halfSize.y)*0.9));
    vec3 optical=texture2D(texUnit,sourceUv).rgb;
    if(surfaceFinish==0 || refractionStrength>0.001)
        optical=snellsRefraction(position,halfSize,normalRadii,
            min(halfSize.x,halfSize.y),d,concave).color.rgb;
    float clearRim=1.0-smoothstep(3.0,min(40.0,min(halfSize.x,halfSize.y)*0.8),inside);
    if(liquidStrength!=1.0) {
        float width=mix(0.35,1.65,clamp(liquidStrength/2.0,0.0,1.0));
        clearRim=(1.0-smoothstep(3.0*width,min(40.0,min(halfSize.x,halfSize.y)*0.8)*width,inside))
                 *min(liquidStrength,1.0);
    }
    if(surfaceFinish==3)clearRim=0.0;
    vec3 bodyRgb=texture2D(bodyUnit,sourceUv).rgb;
    if(clarityAmount>0.0) {
        vec3 raw=texture2D(sourceUnit,sourceUv).rgb;
        bodyRgb=mix(bodyRgb,raw,clarityAmount);
        optical=mix(optical,raw,clarityAmount);
    }
    vec3 rgb=mix(bodyRgb,optical,clearRim);
    float lum=dot(rgb,vec3(0.299,0.587,0.114));
    // Neutral adaptive scrim: no blue pigment or near-opaque graphite fill.
    // White reaches ~145/255 in the body, clear edges keep 88% transmission.
    float scrim=mix(0.16+0.27*smoothstep(0.25,0.95,lum),0.12,clearRim);
    rgb=mix(vec3(lum),rgb,chromaStrength)*(1.0-scrim*shadeStrength*mix(1.0,0.15,lightSurface));
    // Nested glass samples the already-rendered panel, never icons/text.
    // Do not apply the panel's dark scrim or saturation a second time.
    if(controlMode>0) {
        rgb=mix(texture2D(bodyUnit,sourceUv).rgb,optical,1.0-smoothstep(2.0,12.0,inside));
        rgb=mix(rgb,vec3(1.0),controlMode==2 ? 0.035 : 0.075);
        if(controlMode==2) rgb*=0.91;
    }
    vec3 soft=applySoftMaterial(rgb,position,halfSize,radii,d,edgeFactor);
    rgb=mix(soft,rgb,lightSurface*0.82);
    // NextKde's clear/soft presets disable broad reflection. The Dock uses
    // one bounded edge contribution, rather than extrapolating the glints and
    // adding a second bright caustic over the same upper-left corner.
    float glintWeight=surfaceFinish>0 ? clamp(highlightStrength,0.0,1.0) : highlightStrength;
    if(surfaceFinish!=1)rgb=mix(rgb,applyLiquidGlints(rgb,position,halfSize,radii,d,aa),glintWeight*mix(1.0,0.25,lightSurface));
    // Inner caustic: directional, curved, fades inward rather than a flat frame.
    vec2 normal=gradSdRoundedBox(position,halfSize,panelRadius);
    float facing=pow(max(dot(normalize(normal+vec2(0.0001)),
        normalize(vec2(-0.65,0.76))),0.0),3.0);
    float caustic=exp(-pow((inside-4.0)/2.4,2.0));
    if(surfaceFinish==0)rgb+=vec3(0.105,0.12,0.14)*caustic*facing*highlightStrength*mix(1.0,0.25,lightSurface);
    if(surfaceFinish==1) {
        // Low-height clear glass: a curved, continuous rim instead of a
        // broad corner hotspot. No refraction is needed for this finish.
        float rim=exp(-pow((inside-1.35)/1.15,2.0));
        float inner=exp(-pow((inside-4.2)/2.0,2.0));
        float shine=clamp(highlightStrength,0.0,1.0)*(rim*(0.20+0.30*facing)+inner*0.06);
        rgb=mix(rgb,vec3(0.98,0.995,1.0),shine);
        rgb*=1.0-rim*(1.0-facing)*0.04;
    }
    if(adaptiveSmoke.x>0.0 && controlMode==0) {
        // One luminance decision for the whole card. Preserve colour/detail
        // with a bounded slope, instead of a separate gray/black material on
        // each side of a bright-window boundary. Keep Snell only in a fine rim.
        float narrowRim=1.0-smoothstep(0.8,5.0,inside);
        vec3 scene=mix(texture2D(bodyUnit,sourceUv).rgb,optical,narrowRim*0.35);
        vec3 smoke=vec3(0.17+0.10*adaptiveSmoke.y)+(scene-vec3(adaptiveSmoke.y))*0.22;
        float line=exp(-pow((inside-1.0)/0.75,2.0));
        float inner=exp(-pow((inside-3.2)/1.6,2.0));
        smoke+=vec3(0.16,0.18,0.20)*line*(0.55+0.45*facing);
        smoke+=vec3(0.025)*inner*facing;
        rgb=mix(rgb,smoke,adaptiveSmoke.x);
    }
    if (adaptiveSmoke.y >= 0.0 && controlMode == 0) {
        // Reserve two 8-bit steps for grain. The reading area stays below
        // #525252 (7:1 with #eef3fa), with a smooth shoulder for bright detail.
        float peak = max(max(rgb.r, rgb.g), rgb.b);
        float excess = max(0.0, peak - 72.0/255.0);
        float shoulder = 72.0/255.0 + excess / (1.0 + excess*(255.0/8.0));
        rgb *= mix(1.0, min(1.0, shoulder/max(peak, 0.0001)), smoothstep(4.0, 8.0, inside));
    }
    float coverage=1.0-smoothstep(-aa*0.5,aa*0.5,d);
    if(shaped>0) coverage=texture2D(shapeUnit,uv).b;
    else if(preciseCorners!=0 && abs(d)<aa &&
            all(greaterThan(abs(position),halfSize-vec2(panelRadius)))) {
        // Integrate only pixels crossing an arc. The optical samples stay at 1x.
        vec2 pixelSize=panelSize/max(vec2(1.0),floor(panelSize*viewportScale+0.5));
        float hits=0.0;
        for(int j=0;j<4;++j) for(int i=0;i<4;++i) {
            vec2 samplePos=position+(vec2(float(i),float(j))-1.5)*pixelSize*0.25;
            hits+=1.0-step(0.0,roundedBoxDist(samplePos,halfSize,radii));
        }
        coverage=hits/16.0;
    }
    // A subtractive tint leaves the strongest wallpaper channel unchanged.
    if (controlMode == 0) {
        float peak = max(max(ambientTint.r, ambientTint.g), ambientTint.b);
        rgb *= 1.0 - ambientTint.a * (peak - ambientTint.rgb);
    }
    rgb = clamp(rgb, 0.0, 1.0);
    if (grainEnabled != 0) {
        // Permute all 64 ranks of an 8x8 device-pixel tile, centred on zero.
        vec2 cell = mod(floor(gl_FragCoord.xy), 8.0);
        float n = cell.x + 8.0 * cell.y;
        float rank = mod(2.0*n*n + 37.0*n + 17.0, 64.0);
        float room = min(min(min(rgb.r, rgb.g), rgb.b), 1.0-max(max(rgb.r, rgb.g), rgb.b));
        rgb += (rank / 63.0 - 0.5) * (3.0/255.0) * clamp(room*128.0, 0.0, 1.0) * coverage;
    }
    // QOpenGLFramebufferObject::toImage returns premultiplied ARGB.
    // Straight RGB at alpha=0 caused coloured square-corner leaks in QPainter.
    gl_FragColor=vec4(clamp(rgb,0.0,1.0)*coverage,coverage);
})GLSL";
    if (!program.addCacheableShaderFromSourceCode(QOpenGLShader::Vertex,vertex)
        || !program.addCacheableShaderFromSourceCode(QOpenGLShader::Fragment,fragment)
        || !program.link()) {
        qWarning() << "[NextKdeGlass] shader fallback:" << program.log();
        context.doneCurrent();
        return false;
    }
    const QByteArray kawaseDownFrag =
        "#version 120\nuniform sampler2D uTex; uniform vec2 uHalfPixel; uniform float uOffset;\n"
        "varying vec2 uv;\nvoid main(){\n"
        "vec4 sum=texture2D(uTex,uv)*4.0;\n"
        "sum+=texture2D(uTex,uv-uHalfPixel*uOffset);\n"
        "sum+=texture2D(uTex,uv+uHalfPixel*uOffset);\n"
        "sum+=texture2D(uTex,uv+vec2(uHalfPixel.x,-uHalfPixel.y)*uOffset);\n"
        "sum+=texture2D(uTex,uv-vec2(uHalfPixel.x,-uHalfPixel.y)*uOffset);\n"
        "gl_FragColor=sum/8.0;}";
    const QByteArray kawaseUpFrag =
        "#version 120\nuniform sampler2D uTex; uniform vec2 uHalfPixel; uniform float uOffset;\n"
        "varying vec2 uv;\nvoid main(){\n"
        "vec2 o=uHalfPixel*uOffset;\n"
        "vec4 sum=texture2D(uTex,uv+vec2(-o.x*2.0,0.0));\n"
        "sum+=texture2D(uTex,uv+vec2(-o.x,o.y))*2.0;\n"
        "sum+=texture2D(uTex,uv+vec2(0.0,o.y*2.0));\n"
        "sum+=texture2D(uTex,uv+vec2(o.x,o.y))*2.0;\n"
        "sum+=texture2D(uTex,uv+vec2(o.x*2.0,0.0));\n"
        "sum+=texture2D(uTex,uv+vec2(o.x,-o.y))*2.0;\n"
        "sum+=texture2D(uTex,uv+vec2(0.0,-o.y*2.0));\n"
        "sum+=texture2D(uTex,uv+vec2(-o.x,-o.y))*2.0;\n"
        "gl_FragColor=sum/12.0;}";
    kawaseDownProgram=std::make_unique<QOpenGLShaderProgram>();
    kawaseUpProgram=std::make_unique<QOpenGLShaderProgram>();
    if (!kawaseDownProgram->addCacheableShaderFromSourceCode(QOpenGLShader::Vertex,kawaseVertex)
        || !kawaseDownProgram->addCacheableShaderFromSourceCode(QOpenGLShader::Fragment,kawaseDownFrag)
        || !kawaseDownProgram->link()) {
        qWarning() << "[NextKdeGlass] kawase down shader:" << kawaseDownProgram->log();
        context.doneCurrent();
        return false;
    }
    if (!kawaseUpProgram->addCacheableShaderFromSourceCode(QOpenGLShader::Vertex,kawaseVertex)
        || !kawaseUpProgram->addCacheableShaderFromSourceCode(QOpenGLShader::Fragment,kawaseUpFrag)
        || !kawaseUpProgram->link()) {
        qWarning() << "[NextKdeGlass] kawase up shader:" << kawaseUpProgram->log();
        context.doneCurrent();
        return false;
    }
    context.doneCurrent();
    return true;
    }

    static void configureColorTexture(QOpenGLFunctions *gl, GLuint texture) {
        gl->glBindTexture(GL_TEXTURE_2D, texture);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    static QSize halfSizeOf(QSize size) {
        return QSize(qMax(1, size.width() / 2), qMax(1, size.height() / 2));
    }

    std::unique_ptr<QOpenGLFramebufferObject> makeColorTarget(QOpenGLFunctions *gl, QSize size) {
        auto fbo = std::make_unique<QOpenGLFramebufferObject>(size, QOpenGLFramebufferObject::NoAttachment);
        if (!fbo->isValid()) return {};
        configureColorTexture(gl, fbo->texture());
        return fbo;
    }

    void drawTriangle(QOpenGLFunctions *gl, QOpenGLShaderProgram &program) {
        const GLfloat triangle[]={-1,-1,3,-1,-1,3};
        const int loc=program.attributeLocation("aPosition");
        program.enableAttributeArray(loc);
        program.setAttributeArray(loc,GL_FLOAT,triangle,2);
        gl->glDrawArrays(GL_TRIANGLES,0,3);
        program.disableAttributeArray(loc);
    }

    bool kawasePass(QOpenGLFunctions *gl, QOpenGLShaderProgram &program, GLuint src,
                    QOpenGLFramebufferObject &dst, QSize srcSize, float offset) {
        if (!dst.bind()) return false;
        gl->glViewport(0, 0, dst.width(), dst.height());
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, src);
        program.bind();
        program.setUniformValue("uTex", 0);
        program.setUniformValue("uHalfPixel", QVector2D(0.5f / dst.width(), 0.5f / dst.height()));
        program.setUniformValue("uOffset", offset);
        drawTriangle(gl, program);
        program.release();
        dst.release();
        Q_UNUSED(srcSize);
        return true;
    }

    struct KawaseTargets {
        QSize size;
        qint64 sourceKey = 0;
        std::unique_ptr<QOpenGLFramebufferObject> down1, down2, up1, body, clear;
    };

    const KawaseTargets *ensureKawase(QOpenGLFunctions *gl, const QImage &source) {
        if (source.isNull() || !kawaseDownProgram || !kawaseUpProgram) return nullptr;
        const QSize full = source.size();
        if (full.width() > maxTextureSize || full.height() > maxTextureSize) return nullptr;
        const QSize half = halfSizeOf(full);
        const QSize quarter = halfSizeOf(half);
        auto it = std::find_if(kawaseCache.begin(), kawaseCache.end(),
                               [full](const KawaseTargets &targets) { return targets.size == full; });
        if (it != kawaseCache.end()) {
            kawaseCache.splice(kawaseCache.begin(), kawaseCache, it);
        } else {
            constexpr std::size_t maxEntries = 4;
            if (kawaseCache.size() >= maxEntries) kawaseCache.pop_back();
            KawaseTargets targets;
            targets.size = full;
            targets.down1 = makeColorTarget(gl, half);
            targets.down2 = makeColorTarget(gl, quarter);
            targets.up1 = makeColorTarget(gl, half);
            targets.body = makeColorTarget(gl, full);
            targets.clear = makeColorTarget(gl, full);
            if (!targets.down1 || !targets.down2 || !targets.up1 || !targets.body || !targets.clear)
                return nullptr;
            kawaseCache.push_front(std::move(targets));
        }
        auto &targets = kawaseCache.front();
        if (targets.sourceKey == source.cacheKey()) return &targets;
        auto run = [&](float offset, QOpenGLFramebufferObject &output) {
            return kawasePass(gl, *kawaseDownProgram, sourceSlot.id, *targets.down1, full, offset)
                && kawasePass(gl, *kawaseDownProgram, targets.down1->texture(), *targets.down2, half, offset)
                && kawasePass(gl, *kawaseUpProgram, targets.down2->texture(), *targets.up1, quarter, offset)
                && kawasePass(gl, *kawaseUpProgram, targets.up1->texture(), output, half, offset);
        };
        // The textures are overwritten in place; a failed pass invalidates the
        // cached content but leaves the allocations available for the next draw.
        targets.sourceKey = 0;
        if (!run(1.0f, *targets.body) || !run(0.5f, *targets.clear)) return nullptr;
        targets.sourceKey = source.cacheKey();
        return &targets;
    }

    QImage draw(const QImage &source, const QRect &pixels, QSize logical, qreal dpr,
                  float radius, const QImage &shape, const LiquidOpticsRenderer &material,
                  int control, QVector2D smoke) {
    const int finish = int(material.m_finish);
    const float refraction = material.m_refraction, liquidStrength = material.m_liquidStrength;
    auto *gl=context.functions();
    auto &program=*programStorage;
    if (source.isNull() || pixels.isEmpty()) return {};
    if (pixels.width() > maxTextureSize || pixels.height() > maxTextureSize) return {};
    if (!sourceSlot.upload(gl, source, maxTextureSize)) return {};
    const auto *blurred = control ? nullptr : ensureKawase(gl, source);
    if (!framebuffer || framebuffer->size()!=pixels.size())
        framebuffer=std::make_unique<QOpenGLFramebufferObject>(pixels.size());
    auto &fbo=*framebuffer;
    if (!fbo.isValid() || !fbo.bind()) return {};
    QImage shapeInput=shape;
    if (shapeInput.isNull()) { shapeInput=QImage(1,1,QImage::Format_RGB32); shapeInput.fill(Qt::black); }
    if (!shapeSlot.upload(gl, shapeInput, maxTextureSize)) {
        fbo.release();
        return {};
    }
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, shapeSlot.id);
    gl->glActiveTexture(GL_TEXTURE3);
    gl->glBindTexture(GL_TEXTURE_2D, sourceSlot.id);
    if (blurred) {
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, blurred->body->texture());
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, blurred->clear->texture());
    } else {
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, sourceSlot.id);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, sourceSlot.id);
    }
    gl->glViewport(0,0,pixels.width(),pixels.height());
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_DEPTH_TEST);
    program.bind();
    program.setUniformValue("texUnit",0);
    program.setUniformValue("bodyUnit",1);
    program.setUniformValue("shapeUnit",2);
    program.setUniformValue("sourceUnit",3);
    program.setUniformValue("clarityAmount", float(material.m_clarity));
    program.setUniformValue("shaped",shape.isNull() ? 0 : 1);
    program.setUniformValue("panelSize",QVector2D(logical.width(),logical.height()));
    const float srcW = float(qMax(1, source.width()));
    const float srcH = float(qMax(1, source.height()));
    const QVector2D uvMin(pixels.x() / srcW, pixels.y() / srcH);
    const QVector2D uvMax((pixels.x() + pixels.width()) / srcW,
                          (pixels.y() + pixels.height()) / srcH);
    program.setUniformValue("sourceUvMin", uvMin);
    program.setUniformValue("sourceUvMax", uvMax);
    program.setUniformValue("halfpixel", QVector2D((uvMax.x() - uvMin.x()) / qMax(1, logical.width()),
                                                   (uvMax.y() - uvMin.y()) / qMax(1, logical.height())));
    program.setUniformValue("viewportScale",float(qMax(1.0, dpr)));
    program.setUniformValue("panelRadius",float(GlassCorners::span(logical, radius, material.m_cornerExponent)));
    program.setUniformValue("controlMode",control);
    program.setUniformValue("surfaceFinish",finish);
    program.setUniformValue("edgeSizePixels",control ? 5.5f : qMin(22.f,qMin(logical.width(),logical.height())*.24f));
    const bool dock=finish>0&&!control;
    const float lens=dock ? (finish==3?0.f:qMin(1.f,liquidStrength)*(finish==2?.28f:qMin(1.f,refraction/3.5f))) : 1.f;
    program.setUniformValue("refractionStrength",lens);
    program.setUniformValue("refractionNormalPow",dock?5.f:2.f);
    program.setUniformValue("refractionRGBFringing",dock?0.f:control ? 0.35f : 0.65f);
    const int shortSide = qMin(logical.width(), logical.height());
    const bool capsule = shortSide <= 48 && radius / shortSide > .42f;
    const float offset = control ? .55f : (dock && finish != 1 ? 0.f : refraction*liquidStrength);
    program.setUniformValue("refractionOffsetStrength", offset * (capsule ? .62f : 1.f));
    program.setUniformValue("liquidStrength",liquidStrength);
    program.setUniformValue("materialSoftness",dock?(finish==2?.65f:finish==3?1.f:0.f):0.f);
    program.setUniformValue("materialReflectionStrength",dock?(finish==3?.12f:0.f):control ? 0.28f : 0.14f);
    program.setUniformValue("cornerExponent",float(material.m_cornerExponent));
    program.setUniformValue("lightSurface",float(material.m_lightSurface));
    program.setUniformValue("adaptiveSmoke",smoke);
    program.setUniformValue("preciseCorners",int(material.m_preciseCorners && !control));
    program.setUniformValue("grainEnabled", int(material.m_grain));
    const QColor &tint = material.m_ambientTint;
    program.setUniformValue("ambientTint", QVector4D(tint.redF(), tint.greenF(), tint.blueF(), material.m_tintAmount));
    program.setUniformValue("shadeStrength",float(material.m_shade/.58));
    program.setUniformValue("highlightStrength",float(dock ? material.m_highlight : material.m_highlight/.55));
    program.setUniformValue("chromaStrength",float(material.m_chroma));
    drawTriangle(gl, program);
    const bool glError = gl->glGetError() != GL_NO_ERROR;
    const QImage result = glError ? QImage() : fbo.toImage();
    program.release();
    fbo.release();
    return result;
    }

    QOffscreenSurface surface;
    QOpenGLContext context;
    std::unique_ptr<QOpenGLShaderProgram> programStorage;
    std::unique_ptr<QOpenGLShaderProgram> kawaseDownProgram;
    std::unique_ptr<QOpenGLShaderProgram> kawaseUpProgram;
    std::unique_ptr<QOpenGLFramebufferObject> framebuffer;
    std::list<KawaseTargets> kawaseCache;
    TextureSlot sourceSlot;
    TextureSlot shapeSlot;
    int maxTextureSize = 4096;
    bool attempted=false;
    bool ready=false;
};

static void initializeOpticsResources() { Q_INIT_RESOURCE(liquid_optics); }
LiquidOpticsRenderer::LiquidOpticsRenderer() { initializeOpticsResources(); }
void LiquidOpticsRenderer::setOptics(qreal refraction,qreal shade,qreal highlight,qreal chroma) {
    m_refraction=qBound(0.,refraction,8.);m_shade=qBound(.15,shade,.95);m_highlight=qBound(0.,highlight,1.);
    m_chroma=qBound(0.,chroma,1.3);
}
void LiquidOpticsRenderer::setAmbientTint(const QColor &tint, qreal amount)
{
    m_ambientTint = tint.isValid() ? tint : QColor(Qt::black);
    m_tintAmount = tint.isValid() ? qBound(0., amount, 1.) : 0.;
}

QColor LiquidOpticsRenderer::sampledBackdropTint(const QRect &logicalRect) const
{
    if (m_source.isNull() || logicalRect.isEmpty()) return {};
    const qreal dpr = m_source.devicePixelRatio();
    const QRect region = QRect(qRound(logicalRect.x()*dpr), qRound(logicalRect.y()*dpr),
                               qMax(1, qRound(logicalRect.width()*dpr)), qMax(1, qRound(logicalRect.height()*dpr)))
                         .intersected(m_source.rect());
    if (region.isEmpty()) return {};
    int red = 0, green = 0, blue = 0;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const QColor c = m_source.pixelColor(region.x() + (2*x+1)*region.width()/32,
                                                 region.y() + (2*y+1)*region.height()/32);
            red += c.red(); green += c.green(); blue += c.blue();
        }
    }
    if (qMax(red, qMax(green, blue)) - qMin(red, qMin(green, blue)) < 16*256) return {};
    return QColor(red/256, green/256, blue/256);
}

qreal LiquidOpticsRenderer::sampledBackdropLuminance(const QRect &logicalRect) const
{
    if (m_source.isNull() || logicalRect.isEmpty()) return 0.0;
    const qreal dpr = m_source.devicePixelRatio();
    const QRect region = QRect(qRound(logicalRect.x()*dpr), qRound(logicalRect.y()*dpr),
                               qMax(1, qRound(logicalRect.width()*dpr)), qMax(1, qRound(logicalRect.height()*dpr)))
                         .intersected(m_source.rect());
    if (region.isEmpty()) return 0.0;
    qreal sum = 0.0;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const QColor c = m_source.pixelColor(region.x() + (2*x+1)*region.width()/32,
                                                 region.y() + (2*y+1)*region.height()/32);
            sum += 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF();
        }
    }
    return qBound(0.0, sum / 256.0, 1.0);
}

void LiquidOpticsRenderer::setMaterial(qreal clarity, qreal liquidStrength) {
    m_clarity=qBound(0.,clarity,1.);
    m_liquidStrength=qBound(0.,liquidStrength,2.);
}
LiquidOpticsRenderer::~LiquidOpticsRenderer() = default;

void LiquidOpticsRenderer::setWallpaper(const QImage &source)
{
    if (source.cacheKey() == m_source.cacheKey()
        && source.devicePixelRatio() == m_source.devicePixelRatio()) return;
    m_source = source;
    m_body = {};
    m_clear = {};
    m_gpuMaterialReady = false;
}

void LiquidOpticsRenderer::setPreparedWallpaper(const LiquidMaterial::Prepared &material)
{
    m_source = material.source;
    m_body = material.body;
    m_clear = material.clear;
    ++m_preparationCount;
    m_gpuMaterialReady = true;
}

QImage LiquidOpticsRenderer::renderPanel(const QRect &logicalRect, qreal radius, const QPainterPath &shape)
{
    return renderSurface(logicalRect,radius,shape,0);
}
QImage LiquidOpticsRenderer::renderControl(const QRect &logicalRect, qreal radius, bool pressed)
{
    return renderSurface(logicalRect,radius,{},pressed?2:1);
}
QImage LiquidOpticsRenderer::renderSurface(const QRect &logicalRect, qreal radius, const QPainterPath &shape, int control)
{
    m_usedGpu = false;m_smokeAmount=0;
    if (m_source.isNull() || logicalRect.isEmpty()) return {};
    const qreal dpr = m_source.devicePixelRatio();
    const QRect pixels(qRound(logicalRect.x()*dpr), qRound(logicalRect.y()*dpr),
                       qMax(1, qRound(logicalRect.width()*dpr)),
                       qMax(1, qRound(logicalRect.height()*dpr)));
    auto sampleScene = [&](const QImage &scene) {
        qreal sceneMean=0,brightArea=0;
        if(m_adaptiveSmoke&&!control) {
            for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
                const int sx=qBound(pixels.x(), pixels.x()+int((x+.5)*pixels.width()/16), pixels.right());
                const int sy=qBound(pixels.y(), pixels.y()+int((y+.5)*pixels.height()/16), pixels.bottom());
                const QColor c=scene.pixelColor(qBound(0,sx,scene.width()-1), qBound(0,sy,scene.height()-1));
                const qreal luminance=.299*c.redF()+.587*c.greenF()+.114*c.blueF();
                sceneMean+=luminance/256.;
                const qreal bright=qBound(0.,(luminance-.45)/.40,1.);
                brightArea+=bright*bright*(3-2*bright)/256.;
            }
            const qreal t=qBound(0.,brightArea/.45,1.);
            m_smokeAmount=t*t*(3-2*t);
        }
        return sceneMean;
    };
    qreal sceneMean=sampleScene(m_body.isNull()?m_source:m_body);
    // Radius must fit collapsed title-only fences too.
    radius = qMin(radius, qMin(logicalRect.width(), logicalRect.height())/2.0);
    QImage result;
    if (!gpuDisabled()) {
        if (!m_backend) m_backend = Backend::acquire();
        if (!shape.isEmpty() && (m_shapeField.isNull() || m_cachedShape != shape ||
            m_shapeSize != pixels.size() || !qFuzzyCompare(m_shapeDpr, dpr))) {
            m_shapeField = LiquidOpticsDetail::shapeField(shape, pixels.size(), dpr);
            m_cachedShape = shape;
            m_shapeSize = pixels.size();
            m_shapeDpr = dpr;
        }
        result = m_backend->render(m_source, pixels, logicalRect.size(), dpr, radius,
                                  shape.isEmpty() ? QImage() : m_shapeField, *this, control, QVector2D(m_smokeAmount,m_adaptiveSmoke ? sceneMean : -1.));
        if (!result.isNull() && !control && !m_gpuMaterialReady) {
            m_gpuMaterialReady = true;
            ++m_preparationCount;
        }
    }
    m_usedGpu = !result.isNull();
    QImage body;
    if (!m_usedGpu) {
        if (m_body.isNull() && !control) {
            const QSize logical(qMax(1, qRound(m_source.width()/dpr)),
                                qMax(1, qRound(m_source.height()/dpr)));
            m_body = diffuse(m_source, logical);
            m_clear = diffuse(m_source, logical, 1, 2);
            m_body.setDevicePixelRatio(1);
            m_clear.setDevicePixelRatio(1);
            ++m_preparationCount;
            sceneMean=sampleScene(m_body);
        }
        body = (control?m_source:m_body).copy(pixels);
        QImage clear = (control?m_source:m_clear).copy(pixels);
        body.setDevicePixelRatio(1);clear.setDevicePixelRatio(1);
        if(m_clarity>0) {
            QImage raw=m_source.copy(pixels);raw.setDevicePixelRatio(1);
            { QPainter p(&body);p.setOpacity(m_clarity);p.drawImage(0,0,raw); }
            { QPainter p(&clear);p.setOpacity(m_clarity);p.drawImage(0,0,raw); }
        }
        // Readable, antialiased fallback, explicitly without Snell refraction.
        result = QImage(pixels.size(), QImage::Format_ARGB32_Premultiplied);
        result.fill(Qt::transparent);
        QPainter p(&result);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        if (shape.isEmpty())
            path = GlassCorners::path(QRectF(QPointF(), QSizeF(result.size())), radius*dpr, m_cornerExponent);
        else
            path=QTransform::fromScale(dpr,dpr).map(shape);
        if(m_finish!=Finish::Frosted && (m_finish!=Finish::Original || !qFuzzyCompare(m_liquidStrength,1.0))) {
            // Bounded row sampling, only on cache rebuild. CPU mode still gives
            // the strength control visible curvature, without a render loop.
            const QImage input=body;
            const qreal band=qMax(1.,qMin(22.,qMin(logicalRect.width(),logicalRect.height())*.24)*dpr);
            for(int y=0;y<body.height();++y) {
                auto *out=reinterpret_cast<QRgb *>(body.scanLine(y));
                for(int x=0;x<body.width();++x) {
                    const qreal edge=qBound(0.,1.-qMin(qMin(x,body.width()-1-x),qMin(y,body.height()-1-y))/band,1.);
                    const qreal bend=m_refraction*(m_finish==Finish::Original?m_liquidStrength-1.:m_liquidStrength*.22)*dpr*edge*edge;
                    const int sx=qBound(0,qRound(x+(x<body.width()/2?bend:-bend)),body.width()-1);
                    const int sy=qBound(0,qRound(y+(y<body.height()/2?bend:-bend)),body.height()-1);
                    out[x]=input.pixel(sx,sy);
                }
            }
        }
        if(m_finish!=Finish::Original&&!control) {
            for(int y=0;y<body.height();++y) {
                auto *line=reinterpret_cast<QRgb *>(body.scanLine(y));
                for(int x=0;x<body.width();++x) {
                    const QRgb c=line[x];const qreal luma=.299*qRed(c)+.587*qGreen(c)+.114*qBlue(c);
                    auto channel=[&](int value){return qBound(0,qRound(luma+(value-luma)*m_chroma),255);};
                    line[x]=qRgb(channel(qRed(c)),channel(qGreen(c)),channel(qBlue(c)));
                }
            }
        }
        p.drawImage(0, 0, body);
        p.fillRect(result.rect(), control ? (control==2?QColor(0,0,0,20):QColor(255,255,255,20)) : QColor(0, 0, 0, qRound(180*m_shade*(1.0-.85*m_lightSurface))));
        if(m_finish!=Finish::Original&&!control) {
            // Cache-only CPU finish follows the same restrained inset sheen;
            // no saturated diagonal corner or full bright outline.
            p.save();p.setClipPath(path);
            const qreal softness=m_finish==Finish::Liquid?0.:m_finish==Finish::Soft?.65:1.;
            const qreal band=qMin(result.height()/2.,(3.+8.*softness)*dpr);
            QLinearGradient glow(0,0,0,band);
            glow.setColorAt(0,QColor(239,248,255,qRound(48*m_highlight)));
            glow.setColorAt(1,Qt::transparent);p.fillRect(QRectF(0,0,result.width(),band),glow);
            const qreal inset=radius*dpr+3*dpr;
            QLinearGradient line(inset,0,result.width()-inset,0);
            line.setColorAt(0,Qt::transparent);line.setColorAt(.5,QColor(245,250,255,qRound(80*m_highlight)));line.setColorAt(1,Qt::transparent);
            p.setPen(QPen(QBrush(line),.8*dpr));p.drawLine(QPointF(inset,1.2*dpr),QPointF(result.width()-inset,1.2*dpr));p.restore();
            if(m_finish==Finish::Liquid) {
                QLinearGradient rim(QPointF(),QPointF(result.width(),result.height()));
                rim.setColorAt(0,QColor(245,250,255,qRound(180*m_highlight)));rim.setColorAt(.45,QColor(232,242,255,qRound(32*m_highlight)));rim.setColorAt(1,QColor(245,250,255,qRound(100*m_highlight)));
                p.save();p.setClipPath(path);p.setBrush(Qt::NoBrush);p.setPen(QPen(QBrush(rim),1.2*dpr));p.drawPath(path);p.restore();
            }
        }
        QImage mask(result.size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        { QPainter mp(&mask); mp.setRenderHint(QPainter::Antialiasing); mp.fillPath(path, Qt::white); }
        if (m_preciseCorners && shape.isEmpty() && !control) {
            // Rasterize one bounded quadrant at 4x, then mirror its coverage.
            const int n = qMin(qCeil(GlassCorners::span(result.size(), radius*dpr, m_cornerExponent)),
                               qMin(result.width(),result.height())/2);
            if (n > 0 && n <= 256) {
                QImage corner(n*4,n*4,mask.format());corner.fill(Qt::transparent);
                { QPainter cp(&corner);cp.scale(4,4);cp.fillPath(path,Qt::white); }
                corner=corner.scaled(n,n,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                QPainter mp(&mask);mp.setCompositionMode(QPainter::CompositionMode_Source);
                for (bool right : {false,true}) for (bool bottom : {false,true})
                    mp.drawImage(right?mask.width()-n:0,bottom?mask.height()-n:0,corner.mirrored(right,bottom));
            }
        }
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.drawImage(0, 0, mask);
    }
    const bool readingBody = m_adaptiveSmoke && !control;
    if (!m_usedGpu && (readingBody || m_grain || (!control && m_tintAmount > 0))) {
        const int peak = qMax(m_ambientTint.red(), qMax(m_ambientTint.green(), m_ambientTint.blue()));
        const qreal amount = control ? 0. : m_tintAmount;
        auto gain = [&](int channel) { return 1. - amount*(peak-channel)/255.; };
        const qreal redGain = gain(m_ambientTint.red()), greenGain = gain(m_ambientTint.green());
        const qreal blueGain = gain(m_ambientTint.blue());
        const qreal span = GlassCorners::span(logicalRect.size(), radius, m_cornerExponent);
        for (int y = 0; y < result.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(result.scanLine(y));
            for (int x = 0; x < result.width(); ++x) {
                const QRgb old = line[x];
                const int alpha = qAlpha(old);
                if (!alpha) continue;
                qreal red = qRed(old), green = qGreen(old), blue = qBlue(old);
                if (readingBody) {
                    const qreal qx=qAbs((x+.5)/dpr-logicalRect.width()/2.)-(logicalRect.width()/2.-span);
                    const qreal qy=qAbs((y+.5)/dpr-logicalRect.height()/2.)-(logicalRect.height()/2.-span);
                    qreal norm = qMax(0., qMax(qx, qy));
                    if (qx > 0 && qy > 0)
                        norm = m_cornerExponent == 2. ? std::hypot(qx,qy)
                            : std::pow(std::pow(qx,m_cornerExponent)+std::pow(qy,m_cornerExponent),1./m_cornerExponent);
                    const qreal inside=qMax(0.,span-norm-qMin(qMax(qx,qy),0.));
                    if (m_smokeAmount > 0) {
                        const QRgb scene = body.pixel(x,y);
                        const qreal sheen=std::exp(-std::pow((inside-1.)/.75,2.))*.12;
                        auto smoke = [&](qreal oldValue, int sourceValue) {
                            const qreal tone=.17+.10*sceneMean+(sourceValue/255.-sceneMean)*.22+sheen;
                            return oldValue*(1-m_smokeAmount)+tone*alpha*m_smokeAmount;
                        };
                        red = smoke(red, qRed(scene)); green = smoke(green, qGreen(scene)); blue = smoke(blue, qBlue(scene));
                    }
                    const qreal peak = qMax(red, qMax(green, blue));
                    const qreal excess = peak - 72.*alpha/255.;
                    if (excess > 0 && inside > 4.) {
                        const qreal shoulder = 72.*alpha/255. + excess/(1.+excess*(255./8.)/alpha);
                        const qreal t = qBound(0., (inside-4.)/4., 1.);
                        const qreal scale = 1. + (shoulder/peak-1.)*t*t*(3.-2.*t);
                        red *= scale; green *= scale; blue *= scale;
                    }
                }
                red *= redGain; green *= greenGain; blue *= blueGain;
                qreal noise = 0;
                if (m_grain) {
                    const int n = (x & 7) + 8*((result.height()-1-y) & 7);
                    const int rank = (2*n*n + 37*n + 17) & 63;
                    const qreal room = qMin(qMin(red, qMin(green, blue)), alpha-qMax(red, qMax(green, blue)));
                    const qreal coverage = alpha/255.;
                    noise = (rank/63. - .5) * 3. * coverage*coverage * qBound(0., room*128./alpha, 1.);
                }
                auto channel = [&](qreal value) { return qBound(0, qRound(value+noise), alpha); };
                line[x] = qRgba(channel(red), channel(green), channel(blue), alpha);
            }
        }
    }
    result.setDevicePixelRatio(dpr);
    return result;
}

bool LiquidOpticsRenderer::gpuDisabled()
{
    return qEnvironmentVariableIsSet("UKUI_LIQUID_GLASS_NO_GL")
        || qEnvironmentVariableIsSet("UKUI_FENCES_GLASS_NO_GL")
        || qEnvironmentVariableIsSet("UKUI_FENCES_SAFE_MODE")
        || !LquiEffects::gpuAllowed();
}
