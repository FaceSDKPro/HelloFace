import Foundation

@main struct FaceFlowPresentationTests {
    static func main() {
        guard let language = UserDefaults.standard.stringArray(forKey: "AppleLanguages")?.first,
              ["en", "zh-Hans"].contains(language) else {
            preconditionFailure("Run with an explicit English or Chinese language selection")
        }
        precondition(DemoL10n.language(for: nil) == language)
        let chinese = language == "zh-Hans"
        let actions: [FaceAction] = [.blink, .openMouth, .shakeHead, .nodHead]
        let names = chinese ? ["眨眼", "张嘴", "摇头", "点头"] : ["Blink", "Open mouth", "Shake head", "Nod"]
        precondition(FaceFlowPresentation.actionList(actions) == names.joined(separator: chinese ? "、" : ", "))
        for (index, action) in actions.enumerated() {
            let name = names[index]
            let title = chinese ? "请" + name : name
            for count in [0, actions.count] {
                let step = count == 0 ? 0 : index + 1
                let progress = FaceFlowProgress(stage: .performAction, action: action, stepNumber: step, stepCount: count)
                let prompt = FaceFlowPresentation.guidance(for: progress, capture: false)
                let suffix = chinese ? "（\(step)/\(count)）" : " (\(step)/\(count))"
                precondition(prompt.title == (count == 0 ? title : title + suffix))
                precondition(prompt.speech == name)
                precondition(FaceFlowPresentation.guidance(for: progress, capture: true).speech == nil)
            }
        }
        print("Face guidance passed for \(language) including step counts, action lists and speech")
    }
}
