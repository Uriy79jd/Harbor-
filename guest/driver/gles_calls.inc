/* Written by tools/make_gpu.py. */
DRIVER void glActiveTexture(GLenum texture) { gpu(0, (const uint64_t[]){ (uint64_t)texture }); }
DRIVER void glAttachShader(GLuint program, GLuint shader) { gpu(1, (const uint64_t[]){ (uint64_t)program, (uint64_t)shader }); }
DRIVER void glBindAttribLocation(GLuint program, GLuint index, const GLchar * name) { gpu(2, (const uint64_t[]){ (uint64_t)program, (uint64_t)index, (uint64_t)(uintptr_t)name }); }
DRIVER void glBindBuffer(GLenum target, GLuint buffer) { gpu(3, (const uint64_t[]){ (uint64_t)target, (uint64_t)buffer }); }
DRIVER void glBindFramebuffer(GLenum target, GLuint framebuffer) { gpu(4, (const uint64_t[]){ (uint64_t)target, (uint64_t)framebuffer }); }
DRIVER void glBindRenderbuffer(GLenum target, GLuint renderbuffer) { gpu(5, (const uint64_t[]){ (uint64_t)target, (uint64_t)renderbuffer }); }
DRIVER void glBindTexture(GLenum target, GLuint texture) { gpu(6, (const uint64_t[]){ (uint64_t)target, (uint64_t)texture }); }
DRIVER void glBlendColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha) { gpu(7, (const uint64_t[]){ bits(red), bits(green), bits(blue), bits(alpha) }); }
DRIVER void glBlendEquation(GLenum mode) { gpu(8, (const uint64_t[]){ (uint64_t)mode }); }
DRIVER void glBlendEquationSeparate(GLenum modeRGB, GLenum modeAlpha) { gpu(9, (const uint64_t[]){ (uint64_t)modeRGB, (uint64_t)modeAlpha }); }
DRIVER void glBlendFunc(GLenum sfactor, GLenum dfactor) { gpu(10, (const uint64_t[]){ (uint64_t)sfactor, (uint64_t)dfactor }); }
DRIVER void glBlendFuncSeparate(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha) { gpu(11, (const uint64_t[]){ (uint64_t)sfactorRGB, (uint64_t)dfactorRGB, (uint64_t)sfactorAlpha, (uint64_t)dfactorAlpha }); }
DRIVER void glBufferData(GLenum target, GLsizeiptr size, const void * data, GLenum usage) { gpu(12, (const uint64_t[]){ (uint64_t)target, (uint64_t)size, (uint64_t)(uintptr_t)data, (uint64_t)usage }); }
DRIVER void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void * data) { gpu(13, (const uint64_t[]){ (uint64_t)target, (uint64_t)offset, (uint64_t)size, (uint64_t)(uintptr_t)data }); }
DRIVER GLenum glCheckFramebufferStatus(GLenum target) { return (GLenum)gpu(14, (const uint64_t[]){ (uint64_t)target }); }
DRIVER void glClear(GLbitfield mask) { gpu(15, (const uint64_t[]){ (uint64_t)mask }); }
DRIVER void glClearColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha) { gpu(16, (const uint64_t[]){ bits(red), bits(green), bits(blue), bits(alpha) }); }
DRIVER void glClearDepthf(GLfloat d) { gpu(17, (const uint64_t[]){ bits(d) }); }
DRIVER void glClearStencil(GLint s) { gpu(18, (const uint64_t[]){ (uint64_t)s }); }
DRIVER void glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha) { gpu(19, (const uint64_t[]){ (uint64_t)red, (uint64_t)green, (uint64_t)blue, (uint64_t)alpha }); }
DRIVER void glCompileShader(GLuint shader) { gpu(20, (const uint64_t[]){ (uint64_t)shader }); }
DRIVER void glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void * data) { gpu(21, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height, (uint64_t)border, (uint64_t)imageSize, (uint64_t)(uintptr_t)data }); }
DRIVER void glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void * data) { gpu(22, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)xoffset, (uint64_t)yoffset, (uint64_t)width, (uint64_t)height, (uint64_t)format, (uint64_t)imageSize, (uint64_t)(uintptr_t)data }); }
DRIVER void glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border) { gpu(23, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)internalformat, (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height, (uint64_t)border }); }
DRIVER void glCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height) { gpu(24, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)xoffset, (uint64_t)yoffset, (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height }); }
DRIVER GLuint glCreateProgram(void) { return (GLuint)gpu(25, (const uint64_t[]){ 0 }); }
DRIVER GLuint glCreateShader(GLenum type) { return (GLuint)gpu(26, (const uint64_t[]){ (uint64_t)type }); }
DRIVER void glCullFace(GLenum mode) { gpu(27, (const uint64_t[]){ (uint64_t)mode }); }
DRIVER void glDeleteBuffers(GLsizei n, const GLuint * buffers) { gpu(28, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)buffers }); }
DRIVER void glDeleteFramebuffers(GLsizei n, const GLuint * framebuffers) { gpu(29, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)framebuffers }); }
DRIVER void glDeleteProgram(GLuint program) { gpu(30, (const uint64_t[]){ (uint64_t)program }); }
DRIVER void glDeleteRenderbuffers(GLsizei n, const GLuint * renderbuffers) { gpu(31, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)renderbuffers }); }
DRIVER void glDeleteShader(GLuint shader) { gpu(32, (const uint64_t[]){ (uint64_t)shader }); }
DRIVER void glDeleteTextures(GLsizei n, const GLuint * textures) { gpu(33, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)textures }); }
DRIVER void glDepthFunc(GLenum func) { gpu(34, (const uint64_t[]){ (uint64_t)func }); }
DRIVER void glDepthMask(GLboolean flag) { gpu(35, (const uint64_t[]){ (uint64_t)flag }); }
DRIVER void glDepthRangef(GLfloat n, GLfloat f) { gpu(36, (const uint64_t[]){ bits(n), bits(f) }); }
DRIVER void glDetachShader(GLuint program, GLuint shader) { gpu(37, (const uint64_t[]){ (uint64_t)program, (uint64_t)shader }); }
DRIVER void glDisable(GLenum cap) { gpu(38, (const uint64_t[]){ (uint64_t)cap }); }
DRIVER void glDisableVertexAttribArray(GLuint index) { gpu(39, (const uint64_t[]){ (uint64_t)index }); }
DRIVER void glDrawArrays(GLenum mode, GLint first, GLsizei count) { gpu(40, (const uint64_t[]){ (uint64_t)mode, (uint64_t)first, (uint64_t)count }); }
DRIVER void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void * indices) { gpu(41, (const uint64_t[]){ (uint64_t)mode, (uint64_t)count, (uint64_t)type, (uint64_t)(uintptr_t)indices }); }
DRIVER void glEnable(GLenum cap) { gpu(42, (const uint64_t[]){ (uint64_t)cap }); }
DRIVER void glEnableVertexAttribArray(GLuint index) { gpu(43, (const uint64_t[]){ (uint64_t)index }); }
DRIVER void glFinish(void) { gpu(44, (const uint64_t[]){ 0 }); }
DRIVER void glFlush(void) { gpu(45, (const uint64_t[]){ 0 }); }
DRIVER void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer) { gpu(46, (const uint64_t[]){ (uint64_t)target, (uint64_t)attachment, (uint64_t)renderbuffertarget, (uint64_t)renderbuffer }); }
DRIVER void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) { gpu(47, (const uint64_t[]){ (uint64_t)target, (uint64_t)attachment, (uint64_t)textarget, (uint64_t)texture, (uint64_t)level }); }
DRIVER void glFrontFace(GLenum mode) { gpu(48, (const uint64_t[]){ (uint64_t)mode }); }
DRIVER void glGenBuffers(GLsizei n, GLuint * buffers) { gpu(49, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)buffers }); }
DRIVER void glGenerateMipmap(GLenum target) { gpu(50, (const uint64_t[]){ (uint64_t)target }); }
DRIVER void glGenFramebuffers(GLsizei n, GLuint * framebuffers) { gpu(51, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)framebuffers }); }
DRIVER void glGenRenderbuffers(GLsizei n, GLuint * renderbuffers) { gpu(52, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)renderbuffers }); }
DRIVER void glGenTextures(GLsizei n, GLuint * textures) { gpu(53, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)textures }); }
DRIVER void glGetActiveAttrib(GLuint program, GLuint index, GLsizei bufSize, GLsizei * length, GLint * size, GLenum * type, GLchar * name) { gpu(54, (const uint64_t[]){ (uint64_t)program, (uint64_t)index, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)size, (uint64_t)(uintptr_t)type, (uint64_t)(uintptr_t)name }); }
DRIVER void glGetActiveUniform(GLuint program, GLuint index, GLsizei bufSize, GLsizei * length, GLint * size, GLenum * type, GLchar * name) { gpu(55, (const uint64_t[]){ (uint64_t)program, (uint64_t)index, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)size, (uint64_t)(uintptr_t)type, (uint64_t)(uintptr_t)name }); }
DRIVER void glGetAttachedShaders(GLuint program, GLsizei maxCount, GLsizei * count, GLuint * shaders) { gpu(56, (const uint64_t[]){ (uint64_t)program, (uint64_t)maxCount, (uint64_t)(uintptr_t)count, (uint64_t)(uintptr_t)shaders }); }
DRIVER GLint glGetAttribLocation(GLuint program, const GLchar * name) { return (GLint)gpu(57, (const uint64_t[]){ (uint64_t)program, (uint64_t)(uintptr_t)name }); }
DRIVER void glGetBooleanv(GLenum pname, GLboolean * data) { gpu(58, (const uint64_t[]){ (uint64_t)pname, (uint64_t)(uintptr_t)data }); }
DRIVER void glGetBufferParameteriv(GLenum target, GLenum pname, GLint * params) { gpu(59, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER GLenum glGetError(void) { return (GLenum)gpu(60, (const uint64_t[]){ 0 }); }
DRIVER void glGetFloatv(GLenum pname, GLfloat * data) { gpu(61, (const uint64_t[]){ (uint64_t)pname, (uint64_t)(uintptr_t)data }); }
DRIVER void glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint * params) { gpu(62, (const uint64_t[]){ (uint64_t)target, (uint64_t)attachment, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetIntegerv(GLenum pname, GLint * data) { gpu(63, (const uint64_t[]){ (uint64_t)pname, (uint64_t)(uintptr_t)data }); }
DRIVER void glGetProgramiv(GLuint program, GLenum pname, GLint * params) { gpu(64, (const uint64_t[]){ (uint64_t)program, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei * length, GLchar * infoLog) { gpu(65, (const uint64_t[]){ (uint64_t)program, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)infoLog }); }
DRIVER void glGetRenderbufferParameteriv(GLenum target, GLenum pname, GLint * params) { gpu(66, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetShaderiv(GLuint shader, GLenum pname, GLint * params) { gpu(67, (const uint64_t[]){ (uint64_t)shader, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei * length, GLchar * infoLog) { gpu(68, (const uint64_t[]){ (uint64_t)shader, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)infoLog }); }
DRIVER void glGetShaderPrecisionFormat(GLenum shadertype, GLenum precisiontype, GLint * range, GLint * precision) { gpu(69, (const uint64_t[]){ (uint64_t)shadertype, (uint64_t)precisiontype, (uint64_t)(uintptr_t)range, (uint64_t)(uintptr_t)precision }); }
DRIVER void glGetShaderSource(GLuint shader, GLsizei bufSize, GLsizei * length, GLchar * source) { gpu(70, (const uint64_t[]){ (uint64_t)shader, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)source }); }
DRIVER const GLubyte * glGetString(GLenum name) { return (const GLubyte *)(uintptr_t)gpu(71, (const uint64_t[]){ (uint64_t)name }); }
DRIVER void glGetTexParameterfv(GLenum target, GLenum pname, GLfloat * params) { gpu(72, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetTexParameteriv(GLenum target, GLenum pname, GLint * params) { gpu(73, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetUniformfv(GLuint program, GLint location, GLfloat * params) { gpu(74, (const uint64_t[]){ (uint64_t)program, (uint64_t)location, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetUniformiv(GLuint program, GLint location, GLint * params) { gpu(75, (const uint64_t[]){ (uint64_t)program, (uint64_t)location, (uint64_t)(uintptr_t)params }); }
DRIVER GLint glGetUniformLocation(GLuint program, const GLchar * name) { return (GLint)gpu(76, (const uint64_t[]){ (uint64_t)program, (uint64_t)(uintptr_t)name }); }
DRIVER void glGetVertexAttribfv(GLuint index, GLenum pname, GLfloat * params) { gpu(77, (const uint64_t[]){ (uint64_t)index, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetVertexAttribiv(GLuint index, GLenum pname, GLint * params) { gpu(78, (const uint64_t[]){ (uint64_t)index, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetVertexAttribPointerv(GLuint index, GLenum pname, void ** pointer) { gpu(79, (const uint64_t[]){ (uint64_t)index, (uint64_t)pname, (uint64_t)(uintptr_t)pointer }); }
DRIVER void glHint(GLenum target, GLenum mode) { gpu(80, (const uint64_t[]){ (uint64_t)target, (uint64_t)mode }); }
DRIVER GLboolean glIsBuffer(GLuint buffer) { return (GLboolean)gpu(81, (const uint64_t[]){ (uint64_t)buffer }); }
DRIVER GLboolean glIsEnabled(GLenum cap) { return (GLboolean)gpu(82, (const uint64_t[]){ (uint64_t)cap }); }
DRIVER GLboolean glIsFramebuffer(GLuint framebuffer) { return (GLboolean)gpu(83, (const uint64_t[]){ (uint64_t)framebuffer }); }
DRIVER GLboolean glIsProgram(GLuint program) { return (GLboolean)gpu(84, (const uint64_t[]){ (uint64_t)program }); }
DRIVER GLboolean glIsRenderbuffer(GLuint renderbuffer) { return (GLboolean)gpu(85, (const uint64_t[]){ (uint64_t)renderbuffer }); }
DRIVER GLboolean glIsShader(GLuint shader) { return (GLboolean)gpu(86, (const uint64_t[]){ (uint64_t)shader }); }
DRIVER GLboolean glIsTexture(GLuint texture) { return (GLboolean)gpu(87, (const uint64_t[]){ (uint64_t)texture }); }
DRIVER void glLineWidth(GLfloat width) { gpu(88, (const uint64_t[]){ bits(width) }); }
DRIVER void glLinkProgram(GLuint program) { gpu(89, (const uint64_t[]){ (uint64_t)program }); }
DRIVER void glPixelStorei(GLenum pname, GLint param) { gpu(90, (const uint64_t[]){ (uint64_t)pname, (uint64_t)param }); }
DRIVER void glPolygonOffset(GLfloat factor, GLfloat units) { gpu(91, (const uint64_t[]){ bits(factor), bits(units) }); }
DRIVER void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void * pixels) { gpu(92, (const uint64_t[]){ (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height, (uint64_t)format, (uint64_t)type, (uint64_t)(uintptr_t)pixels }); }
DRIVER void glReleaseShaderCompiler(void) { gpu(93, (const uint64_t[]){ 0 }); }
DRIVER void glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height) { gpu(94, (const uint64_t[]){ (uint64_t)target, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height }); }
DRIVER void glSampleCoverage(GLfloat value, GLboolean invert) { gpu(95, (const uint64_t[]){ bits(value), (uint64_t)invert }); }
DRIVER void glScissor(GLint x, GLint y, GLsizei width, GLsizei height) { gpu(96, (const uint64_t[]){ (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height }); }
DRIVER void glShaderBinary(GLsizei count, const GLuint * shaders, GLenum binaryFormat, const void * binary, GLsizei length) { gpu(97, (const uint64_t[]){ (uint64_t)count, (uint64_t)(uintptr_t)shaders, (uint64_t)binaryFormat, (uint64_t)(uintptr_t)binary, (uint64_t)length }); }
DRIVER void glShaderSource(GLuint shader, GLsizei count, const GLchar *const* string, const GLint * length) { gpu(98, (const uint64_t[]){ (uint64_t)shader, (uint64_t)count, (uint64_t)(uintptr_t)string, (uint64_t)(uintptr_t)length }); }
DRIVER void glStencilFunc(GLenum func, GLint ref, GLuint mask) { gpu(99, (const uint64_t[]){ (uint64_t)func, (uint64_t)ref, (uint64_t)mask }); }
DRIVER void glStencilFuncSeparate(GLenum face, GLenum func, GLint ref, GLuint mask) { gpu(100, (const uint64_t[]){ (uint64_t)face, (uint64_t)func, (uint64_t)ref, (uint64_t)mask }); }
DRIVER void glStencilMask(GLuint mask) { gpu(101, (const uint64_t[]){ (uint64_t)mask }); }
DRIVER void glStencilMaskSeparate(GLenum face, GLuint mask) { gpu(102, (const uint64_t[]){ (uint64_t)face, (uint64_t)mask }); }
DRIVER void glStencilOp(GLenum fail, GLenum zfail, GLenum zpass) { gpu(103, (const uint64_t[]){ (uint64_t)fail, (uint64_t)zfail, (uint64_t)zpass }); }
DRIVER void glStencilOpSeparate(GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass) { gpu(104, (const uint64_t[]){ (uint64_t)face, (uint64_t)sfail, (uint64_t)dpfail, (uint64_t)dppass }); }
DRIVER void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void * pixels) { gpu(105, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height, (uint64_t)border, (uint64_t)format, (uint64_t)type, (uint64_t)(uintptr_t)pixels }); }
DRIVER void glTexParameterf(GLenum target, GLenum pname, GLfloat param) { gpu(106, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, bits(param) }); }
DRIVER void glTexParameterfv(GLenum target, GLenum pname, const GLfloat * params) { gpu(107, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glTexParameteri(GLenum target, GLenum pname, GLint param) { gpu(108, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)param }); }
DRIVER void glTexParameteriv(GLenum target, GLenum pname, const GLint * params) { gpu(109, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void * pixels) { gpu(110, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)xoffset, (uint64_t)yoffset, (uint64_t)width, (uint64_t)height, (uint64_t)format, (uint64_t)type, (uint64_t)(uintptr_t)pixels }); }
DRIVER void glUniform1f(GLint location, GLfloat v0) { gpu(111, (const uint64_t[]){ (uint64_t)location, bits(v0) }); }
DRIVER void glUniform1fv(GLint location, GLsizei count, const GLfloat * value) { gpu(112, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform1i(GLint location, GLint v0) { gpu(113, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0 }); }
DRIVER void glUniform1iv(GLint location, GLsizei count, const GLint * value) { gpu(114, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform2f(GLint location, GLfloat v0, GLfloat v1) { gpu(115, (const uint64_t[]){ (uint64_t)location, bits(v0), bits(v1) }); }
DRIVER void glUniform2fv(GLint location, GLsizei count, const GLfloat * value) { gpu(116, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform2i(GLint location, GLint v0, GLint v1) { gpu(117, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0, (uint64_t)v1 }); }
DRIVER void glUniform2iv(GLint location, GLsizei count, const GLint * value) { gpu(118, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) { gpu(119, (const uint64_t[]){ (uint64_t)location, bits(v0), bits(v1), bits(v2) }); }
DRIVER void glUniform3fv(GLint location, GLsizei count, const GLfloat * value) { gpu(120, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform3i(GLint location, GLint v0, GLint v1, GLint v2) { gpu(121, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0, (uint64_t)v1, (uint64_t)v2 }); }
DRIVER void glUniform3iv(GLint location, GLsizei count, const GLint * value) { gpu(122, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) { gpu(123, (const uint64_t[]){ (uint64_t)location, bits(v0), bits(v1), bits(v2), bits(v3) }); }
DRIVER void glUniform4fv(GLint location, GLsizei count, const GLfloat * value) { gpu(124, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform4i(GLint location, GLint v0, GLint v1, GLint v2, GLint v3) { gpu(125, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0, (uint64_t)v1, (uint64_t)v2, (uint64_t)v3 }); }
DRIVER void glUniform4iv(GLint location, GLsizei count, const GLint * value) { gpu(126, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(127, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(128, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(129, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUseProgram(GLuint program) { gpu(130, (const uint64_t[]){ (uint64_t)program }); }
DRIVER void glValidateProgram(GLuint program) { gpu(131, (const uint64_t[]){ (uint64_t)program }); }
DRIVER void glVertexAttrib1f(GLuint index, GLfloat x) { gpu(132, (const uint64_t[]){ (uint64_t)index, bits(x) }); }
DRIVER void glVertexAttrib1fv(GLuint index, const GLfloat * v) { gpu(133, (const uint64_t[]){ (uint64_t)index, (uint64_t)(uintptr_t)v }); }
DRIVER void glVertexAttrib2f(GLuint index, GLfloat x, GLfloat y) { gpu(134, (const uint64_t[]){ (uint64_t)index, bits(x), bits(y) }); }
DRIVER void glVertexAttrib2fv(GLuint index, const GLfloat * v) { gpu(135, (const uint64_t[]){ (uint64_t)index, (uint64_t)(uintptr_t)v }); }
DRIVER void glVertexAttrib3f(GLuint index, GLfloat x, GLfloat y, GLfloat z) { gpu(136, (const uint64_t[]){ (uint64_t)index, bits(x), bits(y), bits(z) }); }
DRIVER void glVertexAttrib3fv(GLuint index, const GLfloat * v) { gpu(137, (const uint64_t[]){ (uint64_t)index, (uint64_t)(uintptr_t)v }); }
DRIVER void glVertexAttrib4f(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) { gpu(138, (const uint64_t[]){ (uint64_t)index, bits(x), bits(y), bits(z), bits(w) }); }
DRIVER void glVertexAttrib4fv(GLuint index, const GLfloat * v) { gpu(139, (const uint64_t[]){ (uint64_t)index, (uint64_t)(uintptr_t)v }); }
DRIVER void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void * pointer) { gpu(140, (const uint64_t[]){ (uint64_t)index, (uint64_t)size, (uint64_t)type, (uint64_t)normalized, (uint64_t)stride, (uint64_t)(uintptr_t)pointer }); }
DRIVER void glViewport(GLint x, GLint y, GLsizei width, GLsizei height) { gpu(141, (const uint64_t[]){ (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height }); }
DRIVER void glReadBuffer(GLenum src) { gpu(142, (const uint64_t[]){ (uint64_t)src }); }
DRIVER void glDrawRangeElements(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type, const void * indices) { gpu(143, (const uint64_t[]){ (uint64_t)mode, (uint64_t)start, (uint64_t)end, (uint64_t)count, (uint64_t)type, (uint64_t)(uintptr_t)indices }); }
DRIVER void glTexImage3D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void * pixels) { gpu(144, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height, (uint64_t)depth, (uint64_t)border, (uint64_t)format, (uint64_t)type, (uint64_t)(uintptr_t)pixels }); }
DRIVER void glTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void * pixels) { gpu(145, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)xoffset, (uint64_t)yoffset, (uint64_t)zoffset, (uint64_t)width, (uint64_t)height, (uint64_t)depth, (uint64_t)format, (uint64_t)type, (uint64_t)(uintptr_t)pixels }); }
DRIVER void glCopyTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLint x, GLint y, GLsizei width, GLsizei height) { gpu(146, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)xoffset, (uint64_t)yoffset, (uint64_t)zoffset, (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height }); }
DRIVER void glCompressedTexImage3D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLsizei imageSize, const void * data) { gpu(147, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height, (uint64_t)depth, (uint64_t)border, (uint64_t)imageSize, (uint64_t)(uintptr_t)data }); }
DRIVER void glCompressedTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLsizei imageSize, const void * data) { gpu(148, (const uint64_t[]){ (uint64_t)target, (uint64_t)level, (uint64_t)xoffset, (uint64_t)yoffset, (uint64_t)zoffset, (uint64_t)width, (uint64_t)height, (uint64_t)depth, (uint64_t)format, (uint64_t)imageSize, (uint64_t)(uintptr_t)data }); }
DRIVER void glGenQueries(GLsizei n, GLuint * ids) { gpu(149, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)ids }); }
DRIVER void glDeleteQueries(GLsizei n, const GLuint * ids) { gpu(150, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)ids }); }
DRIVER GLboolean glIsQuery(GLuint id) { return (GLboolean)gpu(151, (const uint64_t[]){ (uint64_t)id }); }
DRIVER void glBeginQuery(GLenum target, GLuint id) { gpu(152, (const uint64_t[]){ (uint64_t)target, (uint64_t)id }); }
DRIVER void glEndQuery(GLenum target) { gpu(153, (const uint64_t[]){ (uint64_t)target }); }
DRIVER void glGetQueryiv(GLenum target, GLenum pname, GLint * params) { gpu(154, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint * params) { gpu(155, (const uint64_t[]){ (uint64_t)id, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER GLboolean glUnmapBuffer(GLenum target) { return (GLboolean)gpu(156, (const uint64_t[]){ (uint64_t)target }); }
DRIVER void glGetBufferPointerv(GLenum target, GLenum pname, void ** params) { gpu(157, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glDrawBuffers(GLsizei n, const GLenum * bufs) { gpu(158, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)bufs }); }
DRIVER void glUniformMatrix2x3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(159, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix3x2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(160, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix2x4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(161, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix4x2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(162, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix3x4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(163, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniformMatrix4x3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat * value) { gpu(164, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)transpose, (uint64_t)(uintptr_t)value }); }
DRIVER void glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter) { gpu(165, (const uint64_t[]){ (uint64_t)srcX0, (uint64_t)srcY0, (uint64_t)srcX1, (uint64_t)srcY1, (uint64_t)dstX0, (uint64_t)dstY0, (uint64_t)dstX1, (uint64_t)dstY1, (uint64_t)mask, (uint64_t)filter }); }
DRIVER void glRenderbufferStorageMultisample(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height) { gpu(166, (const uint64_t[]){ (uint64_t)target, (uint64_t)samples, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height }); }
DRIVER void glFramebufferTextureLayer(GLenum target, GLenum attachment, GLuint texture, GLint level, GLint layer) { gpu(167, (const uint64_t[]){ (uint64_t)target, (uint64_t)attachment, (uint64_t)texture, (uint64_t)level, (uint64_t)layer }); }
DRIVER void * glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) { return (void *)(uintptr_t)gpu(168, (const uint64_t[]){ (uint64_t)target, (uint64_t)offset, (uint64_t)length, (uint64_t)access }); }
DRIVER void glFlushMappedBufferRange(GLenum target, GLintptr offset, GLsizeiptr length) { gpu(169, (const uint64_t[]){ (uint64_t)target, (uint64_t)offset, (uint64_t)length }); }
DRIVER void glBindVertexArray(GLuint array) { gpu(170, (const uint64_t[]){ (uint64_t)array }); }
DRIVER void glDeleteVertexArrays(GLsizei n, const GLuint * arrays) { gpu(171, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)arrays }); }
DRIVER void glGenVertexArrays(GLsizei n, GLuint * arrays) { gpu(172, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)arrays }); }
DRIVER GLboolean glIsVertexArray(GLuint array) { return (GLboolean)gpu(173, (const uint64_t[]){ (uint64_t)array }); }
DRIVER void glGetIntegeri_v(GLenum target, GLuint index, GLint * data) { gpu(174, (const uint64_t[]){ (uint64_t)target, (uint64_t)index, (uint64_t)(uintptr_t)data }); }
DRIVER void glBeginTransformFeedback(GLenum primitiveMode) { gpu(175, (const uint64_t[]){ (uint64_t)primitiveMode }); }
DRIVER void glEndTransformFeedback(void) { gpu(176, (const uint64_t[]){ 0 }); }
DRIVER void glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) { gpu(177, (const uint64_t[]){ (uint64_t)target, (uint64_t)index, (uint64_t)buffer, (uint64_t)offset, (uint64_t)size }); }
DRIVER void glBindBufferBase(GLenum target, GLuint index, GLuint buffer) { gpu(178, (const uint64_t[]){ (uint64_t)target, (uint64_t)index, (uint64_t)buffer }); }
DRIVER void glTransformFeedbackVaryings(GLuint program, GLsizei count, const GLchar *const* varyings, GLenum bufferMode) { gpu(179, (const uint64_t[]){ (uint64_t)program, (uint64_t)count, (uint64_t)(uintptr_t)varyings, (uint64_t)bufferMode }); }
DRIVER void glGetTransformFeedbackVarying(GLuint program, GLuint index, GLsizei bufSize, GLsizei * length, GLsizei * size, GLenum * type, GLchar * name) { gpu(180, (const uint64_t[]){ (uint64_t)program, (uint64_t)index, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)size, (uint64_t)(uintptr_t)type, (uint64_t)(uintptr_t)name }); }
DRIVER void glVertexAttribIPointer(GLuint index, GLint size, GLenum type, GLsizei stride, const void * pointer) { gpu(181, (const uint64_t[]){ (uint64_t)index, (uint64_t)size, (uint64_t)type, (uint64_t)stride, (uint64_t)(uintptr_t)pointer }); }
DRIVER void glGetVertexAttribIiv(GLuint index, GLenum pname, GLint * params) { gpu(182, (const uint64_t[]){ (uint64_t)index, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetVertexAttribIuiv(GLuint index, GLenum pname, GLuint * params) { gpu(183, (const uint64_t[]){ (uint64_t)index, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glVertexAttribI4i(GLuint index, GLint x, GLint y, GLint z, GLint w) { gpu(184, (const uint64_t[]){ (uint64_t)index, (uint64_t)x, (uint64_t)y, (uint64_t)z, (uint64_t)w }); }
DRIVER void glVertexAttribI4ui(GLuint index, GLuint x, GLuint y, GLuint z, GLuint w) { gpu(185, (const uint64_t[]){ (uint64_t)index, (uint64_t)x, (uint64_t)y, (uint64_t)z, (uint64_t)w }); }
DRIVER void glVertexAttribI4iv(GLuint index, const GLint * v) { gpu(186, (const uint64_t[]){ (uint64_t)index, (uint64_t)(uintptr_t)v }); }
DRIVER void glVertexAttribI4uiv(GLuint index, const GLuint * v) { gpu(187, (const uint64_t[]){ (uint64_t)index, (uint64_t)(uintptr_t)v }); }
DRIVER void glGetUniformuiv(GLuint program, GLint location, GLuint * params) { gpu(188, (const uint64_t[]){ (uint64_t)program, (uint64_t)location, (uint64_t)(uintptr_t)params }); }
DRIVER GLint glGetFragDataLocation(GLuint program, const GLchar * name) { return (GLint)gpu(189, (const uint64_t[]){ (uint64_t)program, (uint64_t)(uintptr_t)name }); }
DRIVER void glUniform1ui(GLint location, GLuint v0) { gpu(190, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0 }); }
DRIVER void glUniform2ui(GLint location, GLuint v0, GLuint v1) { gpu(191, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0, (uint64_t)v1 }); }
DRIVER void glUniform3ui(GLint location, GLuint v0, GLuint v1, GLuint v2) { gpu(192, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0, (uint64_t)v1, (uint64_t)v2 }); }
DRIVER void glUniform4ui(GLint location, GLuint v0, GLuint v1, GLuint v2, GLuint v3) { gpu(193, (const uint64_t[]){ (uint64_t)location, (uint64_t)v0, (uint64_t)v1, (uint64_t)v2, (uint64_t)v3 }); }
DRIVER void glUniform1uiv(GLint location, GLsizei count, const GLuint * value) { gpu(194, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform2uiv(GLint location, GLsizei count, const GLuint * value) { gpu(195, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform3uiv(GLint location, GLsizei count, const GLuint * value) { gpu(196, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glUniform4uiv(GLint location, GLsizei count, const GLuint * value) { gpu(197, (const uint64_t[]){ (uint64_t)location, (uint64_t)count, (uint64_t)(uintptr_t)value }); }
DRIVER void glClearBufferiv(GLenum buffer, GLint drawbuffer, const GLint * value) { gpu(198, (const uint64_t[]){ (uint64_t)buffer, (uint64_t)drawbuffer, (uint64_t)(uintptr_t)value }); }
DRIVER void glClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint * value) { gpu(199, (const uint64_t[]){ (uint64_t)buffer, (uint64_t)drawbuffer, (uint64_t)(uintptr_t)value }); }
DRIVER void glClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat * value) { gpu(200, (const uint64_t[]){ (uint64_t)buffer, (uint64_t)drawbuffer, (uint64_t)(uintptr_t)value }); }
DRIVER void glClearBufferfi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil) { gpu(201, (const uint64_t[]){ (uint64_t)buffer, (uint64_t)drawbuffer, bits(depth), (uint64_t)stencil }); }
DRIVER const GLubyte * glGetStringi(GLenum name, GLuint index) { return (const GLubyte *)(uintptr_t)gpu(202, (const uint64_t[]){ (uint64_t)name, (uint64_t)index }); }
DRIVER void glCopyBufferSubData(GLenum readTarget, GLenum writeTarget, GLintptr readOffset, GLintptr writeOffset, GLsizeiptr size) { gpu(203, (const uint64_t[]){ (uint64_t)readTarget, (uint64_t)writeTarget, (uint64_t)readOffset, (uint64_t)writeOffset, (uint64_t)size }); }
DRIVER void glGetUniformIndices(GLuint program, GLsizei uniformCount, const GLchar *const* uniformNames, GLuint * uniformIndices) { gpu(204, (const uint64_t[]){ (uint64_t)program, (uint64_t)uniformCount, (uint64_t)(uintptr_t)uniformNames, (uint64_t)(uintptr_t)uniformIndices }); }
DRIVER void glGetActiveUniformsiv(GLuint program, GLsizei uniformCount, const GLuint * uniformIndices, GLenum pname, GLint * params) { gpu(205, (const uint64_t[]){ (uint64_t)program, (uint64_t)uniformCount, (uint64_t)(uintptr_t)uniformIndices, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER GLuint glGetUniformBlockIndex(GLuint program, const GLchar * uniformBlockName) { return (GLuint)gpu(206, (const uint64_t[]){ (uint64_t)program, (uint64_t)(uintptr_t)uniformBlockName }); }
DRIVER void glGetActiveUniformBlockiv(GLuint program, GLuint uniformBlockIndex, GLenum pname, GLint * params) { gpu(207, (const uint64_t[]){ (uint64_t)program, (uint64_t)uniformBlockIndex, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetActiveUniformBlockName(GLuint program, GLuint uniformBlockIndex, GLsizei bufSize, GLsizei * length, GLchar * uniformBlockName) { gpu(208, (const uint64_t[]){ (uint64_t)program, (uint64_t)uniformBlockIndex, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)uniformBlockName }); }
DRIVER void glUniformBlockBinding(GLuint program, GLuint uniformBlockIndex, GLuint uniformBlockBinding) { gpu(209, (const uint64_t[]){ (uint64_t)program, (uint64_t)uniformBlockIndex, (uint64_t)uniformBlockBinding }); }
DRIVER void glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instancecount) { gpu(210, (const uint64_t[]){ (uint64_t)mode, (uint64_t)first, (uint64_t)count, (uint64_t)instancecount }); }
DRIVER void glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void * indices, GLsizei instancecount) { gpu(211, (const uint64_t[]){ (uint64_t)mode, (uint64_t)count, (uint64_t)type, (uint64_t)(uintptr_t)indices, (uint64_t)instancecount }); }
DRIVER GLsync glFenceSync(GLenum condition, GLbitfield flags) { return (GLsync)(uintptr_t)gpu(212, (const uint64_t[]){ (uint64_t)condition, (uint64_t)flags }); }
DRIVER GLboolean glIsSync(GLsync sync) { return (GLboolean)gpu(213, (const uint64_t[]){ (uint64_t)(uintptr_t)sync }); }
DRIVER void glDeleteSync(GLsync sync) { gpu(214, (const uint64_t[]){ (uint64_t)(uintptr_t)sync }); }
DRIVER GLenum glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) { return (GLenum)gpu(215, (const uint64_t[]){ (uint64_t)(uintptr_t)sync, (uint64_t)flags, (uint64_t)timeout }); }
DRIVER void glWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) { gpu(216, (const uint64_t[]){ (uint64_t)(uintptr_t)sync, (uint64_t)flags, (uint64_t)timeout }); }
DRIVER void glGetInteger64v(GLenum pname, GLint64 * data) { gpu(217, (const uint64_t[]){ (uint64_t)pname, (uint64_t)(uintptr_t)data }); }
DRIVER void glGetSynciv(GLsync sync, GLenum pname, GLsizei count, GLsizei * length, GLint * values) { gpu(218, (const uint64_t[]){ (uint64_t)(uintptr_t)sync, (uint64_t)pname, (uint64_t)count, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)values }); }
DRIVER void glGetInteger64i_v(GLenum target, GLuint index, GLint64 * data) { gpu(219, (const uint64_t[]){ (uint64_t)target, (uint64_t)index, (uint64_t)(uintptr_t)data }); }
DRIVER void glGetBufferParameteri64v(GLenum target, GLenum pname, GLint64 * params) { gpu(220, (const uint64_t[]){ (uint64_t)target, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGenSamplers(GLsizei count, GLuint * samplers) { gpu(221, (const uint64_t[]){ (uint64_t)count, (uint64_t)(uintptr_t)samplers }); }
DRIVER void glDeleteSamplers(GLsizei count, const GLuint * samplers) { gpu(222, (const uint64_t[]){ (uint64_t)count, (uint64_t)(uintptr_t)samplers }); }
DRIVER GLboolean glIsSampler(GLuint sampler) { return (GLboolean)gpu(223, (const uint64_t[]){ (uint64_t)sampler }); }
DRIVER void glBindSampler(GLuint unit, GLuint sampler) { gpu(224, (const uint64_t[]){ (uint64_t)unit, (uint64_t)sampler }); }
DRIVER void glSamplerParameteri(GLuint sampler, GLenum pname, GLint param) { gpu(225, (const uint64_t[]){ (uint64_t)sampler, (uint64_t)pname, (uint64_t)param }); }
DRIVER void glSamplerParameteriv(GLuint sampler, GLenum pname, const GLint * param) { gpu(226, (const uint64_t[]){ (uint64_t)sampler, (uint64_t)pname, (uint64_t)(uintptr_t)param }); }
DRIVER void glSamplerParameterf(GLuint sampler, GLenum pname, GLfloat param) { gpu(227, (const uint64_t[]){ (uint64_t)sampler, (uint64_t)pname, bits(param) }); }
DRIVER void glSamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat * param) { gpu(228, (const uint64_t[]){ (uint64_t)sampler, (uint64_t)pname, (uint64_t)(uintptr_t)param }); }
DRIVER void glGetSamplerParameteriv(GLuint sampler, GLenum pname, GLint * params) { gpu(229, (const uint64_t[]){ (uint64_t)sampler, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glGetSamplerParameterfv(GLuint sampler, GLenum pname, GLfloat * params) { gpu(230, (const uint64_t[]){ (uint64_t)sampler, (uint64_t)pname, (uint64_t)(uintptr_t)params }); }
DRIVER void glVertexAttribDivisor(GLuint index, GLuint divisor) { gpu(231, (const uint64_t[]){ (uint64_t)index, (uint64_t)divisor }); }
DRIVER void glBindTransformFeedback(GLenum target, GLuint id) { gpu(232, (const uint64_t[]){ (uint64_t)target, (uint64_t)id }); }
DRIVER void glDeleteTransformFeedbacks(GLsizei n, const GLuint * ids) { gpu(233, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)ids }); }
DRIVER void glGenTransformFeedbacks(GLsizei n, GLuint * ids) { gpu(234, (const uint64_t[]){ (uint64_t)n, (uint64_t)(uintptr_t)ids }); }
DRIVER GLboolean glIsTransformFeedback(GLuint id) { return (GLboolean)gpu(235, (const uint64_t[]){ (uint64_t)id }); }
DRIVER void glPauseTransformFeedback(void) { gpu(236, (const uint64_t[]){ 0 }); }
DRIVER void glResumeTransformFeedback(void) { gpu(237, (const uint64_t[]){ 0 }); }
DRIVER void glGetProgramBinary(GLuint program, GLsizei bufSize, GLsizei * length, GLenum * binaryFormat, void * binary) { gpu(238, (const uint64_t[]){ (uint64_t)program, (uint64_t)bufSize, (uint64_t)(uintptr_t)length, (uint64_t)(uintptr_t)binaryFormat, (uint64_t)(uintptr_t)binary }); }
DRIVER void glProgramBinary(GLuint program, GLenum binaryFormat, const void * binary, GLsizei length) { gpu(239, (const uint64_t[]){ (uint64_t)program, (uint64_t)binaryFormat, (uint64_t)(uintptr_t)binary, (uint64_t)length }); }
DRIVER void glProgramParameteri(GLuint program, GLenum pname, GLint value) { gpu(240, (const uint64_t[]){ (uint64_t)program, (uint64_t)pname, (uint64_t)value }); }
DRIVER void glInvalidateFramebuffer(GLenum target, GLsizei numAttachments, const GLenum * attachments) { gpu(241, (const uint64_t[]){ (uint64_t)target, (uint64_t)numAttachments, (uint64_t)(uintptr_t)attachments }); }
DRIVER void glInvalidateSubFramebuffer(GLenum target, GLsizei numAttachments, const GLenum * attachments, GLint x, GLint y, GLsizei width, GLsizei height) { gpu(242, (const uint64_t[]){ (uint64_t)target, (uint64_t)numAttachments, (uint64_t)(uintptr_t)attachments, (uint64_t)x, (uint64_t)y, (uint64_t)width, (uint64_t)height }); }
DRIVER void glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) { gpu(243, (const uint64_t[]){ (uint64_t)target, (uint64_t)levels, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height }); }
DRIVER void glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth) { gpu(244, (const uint64_t[]){ (uint64_t)target, (uint64_t)levels, (uint64_t)internalformat, (uint64_t)width, (uint64_t)height, (uint64_t)depth }); }
DRIVER void glGetInternalformativ(GLenum target, GLenum internalformat, GLenum pname, GLsizei count, GLint * params) { gpu(245, (const uint64_t[]){ (uint64_t)target, (uint64_t)internalformat, (uint64_t)pname, (uint64_t)count, (uint64_t)(uintptr_t)params }); }
