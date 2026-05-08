export default {
  appName: "MIN",
  auth: {
    login: "Sign In", register: "Create Account", username: "Username", password: "Password",
    noAccount: "Don't have an account?", hasAccount: "Already have an account?", loginButton: "Sign In",
    registerButton: "Register", loginSuccess: "Welcome back!", registerSuccess: "Account created!", logout: "Logout",
  },
  errors: {
    userExists: "This username is already taken", invalidCredentials: "Invalid username or password",
    connectionError: "Connection error.", requiredField: "This field is required",
    tryAgainLater: "Please try again later.", encryptionFailed: "Encryption failed.", noEncryptionKeys: "User doesn't have encryption keys.",
    groupKeyError: "Error getting group key.", errorAddingMember: "Error adding member.",
  },
  chat: {
    selectChat: "Select a chat to start messaging", typeMessage: "Type a message...", away: "Away", busy: "Busy",
    newChat: "New Chat", searchPlaceholder: "Search users...", noUsersFound: "No users found",
    alreadyExists: "Already in contacts", online: "Online", offline: "Offline", lastSeen: "Last seen",
    todayAt: "today at", yesterdayAt: "yesterday at", at: "at", minutesAgo: "min ago", hoursAgo: "hr ago", daysAgo: "d ago",
    edited: "Edited", deletedMessage: "Message deleted", yesterday: "Yesterday", edit: "Edit", delete: "Delete",
    createGroup: "Create Group", groupName: "Group Name", groupChat: "Group Chat", encryptedMessage: "Encrypted message",
    decryptionError: "Decryption error", you: "You", reply: "Reply", replyingTo: "Replying to", editGroup: "Group Settings",
    save: "Save", members: "Members", addMember: "Add Member", removeMember: "Remove", leaveGroup: "Leave Group",
    memberAdded: "Member added successfully", memberRemoved: "Member removed successfully", fileTooLarge: "File is too large. Maximum 2.5 MB",
    downloadFile: "Download file", saveImage: "Save image", attachment: "Attachment", groupCreated: "Group created successfully",
  },
  status: { online: "Online", offline: "Offline", away: "Away", busy: "Busy" },
  profile: {
    title: "Profile", editProfile: "Edit Profile", editDescription: "Update your personal information",
    username: "Username", usernameLocked: "Username cannot be changed", displayName: "Display Name",
    saveChanges: "Save Changes", updateSuccess: "Profile updated successfully", updateError: "Failed to update profile",
    security: "Security", changePasswordDesc: "Update your password to keep your account secure", changePassword: "Change Password",
    currentPassword: "Current Password", newPassword: "New Password", confirmPassword: "Confirm New Password",
    updatePassword: "Update Password", passwordChanged: "Password changed successfully", passwordError: "Failed to change password",
    clickToChangeAvatar: "Click the camera icon to change avatar", invalidImageType: "Please select an image file",
    imageTooLarge: "Image is too large. Maximum size is 1 MB", avatarNotImplemented: "Avatar upload is not yet implemented",
  },
  common: { loading: "Loading...", cancel: "Cancel", saving: "Saving..." },
  about: {
    title: "About",
    description: "MIN is a fast and secure messenger with End-to-End encryption.",
    developer: "Developer: @VictorNagibator",
    version: "Version: 1.0.0"
  }
};